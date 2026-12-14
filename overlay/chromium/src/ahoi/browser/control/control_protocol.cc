// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_protocol.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <utility>

#include "base/atomic_sequence_num.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "base/threading/platform_thread.h"
#include "base/threading/thread_restrictions.h"
#include "base/values.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_POSIX)
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "base/files/file_descriptor_watcher_posix.h"
#include "base/files/scoped_file.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"
#endif

namespace ahoi::control {

namespace {

constexpr uint32_t ScopeBit(Scope scope) {
  return 1u << static_cast<uint32_t>(scope);
}

// Used when a response cannot be encoded at all. This is the only hard-coded
// line in the protocol and exists so a serialization bug still yields valid
// NDJSON instead of silence.
constexpr char kEncodingFallback[] =
    "{\"jsonrpc\":\"2.0\",\"ok\":false,\"error\":{\"code\":\"internal\","
    "\"message\":\"response encoding failed\"}}\n";

}  // namespace

int64_t NextConnectionId() {
  static base::AtomicSequenceNumber sequence;
  return int64_t{sequence.GetNext()} + 1;
}

#if BUILDFLAG(IS_POSIX)

namespace {

// Same check Chromium's own UnixDomainServerSocket performs.
bool PeerHasSameUid(int fd) {
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_CHROMEOS) || BUILDFLAG(IS_ANDROID)
  struct ucred credentials = {};
  socklen_t length = sizeof(credentials);
  if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0) {
    return false;
  }
  return credentials.uid == geteuid();
#else
  uid_t peer_uid = 0;
  gid_t peer_gid = 0;
  if (getpeereid(fd, &peer_uid, &peer_gid) != 0) {
    return false;
  }
  return peer_uid == geteuid();
#endif
}

// A client that vanished mid-frame must not raise SIGPIPE.
ssize_t WriteBytes(int fd, const char* data, size_t size) {
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_CHROMEOS) || BUILDFLAG(IS_ANDROID)
  return send(fd, data, size, MSG_NOSIGNAL);
#else
  return write(fd, data, size);
#endif
}

// Removes a socket left behind by a crash. Regular files are never deleted; the
// profile singleton guarantees that no live server shares this path.
bool PrepareSocketPath(const base::FilePath& path) {
  const std::string native = path.value();
  struct stat info = {};
  if (stat(native.c_str(), &info) != 0) {
    return errno == ENOENT;
  }
  if (!S_ISSOCK(info.st_mode)) {
    LOG(ERROR) << "control: refusing to replace a non-socket file";
    return false;
  }
  return unlink(native.c_str()) == 0;
}

// Keeps a restart from unlinking the socket of a newer instance.
void RemoveSocketFileIfOwned(const base::FilePath& path,
                             dev_t device,
                             ino_t inode) {
  const std::string native = path.value();
  struct stat info = {};
  if (stat(native.c_str(), &info) != 0 || !S_ISSOCK(info.st_mode) ||
      info.st_dev != device || info.st_ino != inode) {
    return;
  }
  unlink(native.c_str());
}

}  // namespace

ControlListenSocket CreateControlListenSocket(const base::FilePath& socket_path,
                                              std::string* error) {
  ControlListenSocket result;
  const std::string path = socket_path.value();
  sockaddr_un address = {};
  if (path.empty() || path.size() >= sizeof(address.sun_path)) {
    *error = "socket path exceeds the platform limit";
    return result;
  }

  const base::FilePath profile_path = socket_path.DirName();
  if (!base::DirectoryExists(profile_path) &&
      !base::CreateDirectory(profile_path)) {
    *error = "cannot create the profile directory";
    return result;
  }
  // The socket itself is 0600; the private directory is defense in depth.
  if (chmod(profile_path.value().c_str(), kDirectoryPermissions) != 0) {
    LOG(WARNING) << "control: cannot restrict the profile directory to 0700";
  }
  if (!PrepareSocketPath(socket_path)) {
    *error = "the socket path is not available";
    return result;
  }

  base::ScopedFD fd(socket(AF_UNIX, SOCK_STREAM, 0));
  if (!fd.is_valid()) {
    *error = std::string("cannot create the socket: ") + std::strerror(errno);
    return result;
  }
  address.sun_family = AF_UNIX;
  base::span<char> sun_path(address.sun_path);
  const size_t path_length = std::min(path.size(), sun_path.size() - 1);
  sun_path.first(path_length)
      .copy_from_nonoverlapping(base::span<const char>(path).first(path_length));
  sun_path[path_length] = '\0';
  if (bind(fd.get(), reinterpret_cast<const sockaddr*>(&address),
           sizeof(address)) != 0) {
    *error = std::string("bind failed: ") + std::strerror(errno);
    return result;
  }
  // Fail closed: without 0600 nobody may connect.
  if (chmod(path.c_str(), kSocketFilePermissions) != 0) {
    unlink(path.c_str());
    *error = "cannot restrict the socket to 0600";
    return result;
  }
  if (listen(fd.get(), kListenBacklog) != 0) {
    unlink(path.c_str());
    *error = std::string("listen failed: ") + std::strerror(errno);
    return result;
  }

  base::SetNonBlocking(fd.get());
  base::SetCloseOnExec(fd.get());
#if BUILDFLAG(IS_MAC)
  int no_sigpipe = 1;
  setsockopt(fd.get(), SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe,
             sizeof(no_sigpipe));
#endif

  struct stat info = {};
  if (stat(path.c_str(), &info) != 0) {
    unlink(path.c_str());
    *error = std::string("cannot stat the socket: ") + std::strerror(errno);
    return result;
  }
  result.fd = std::move(fd);
  result.device = info.st_dev;
  result.inode = info.st_ino;
  return result;
}

// NDJSON transport of the control surface: one listening UNIX socket plus a
// non-blocking connection per client. Every member runs on `runner_`; calls
// from other sequences only post. Frames are forwarded through the callbacks
// this object is constructed with, so the caller marshals them to the UI
// thread.

ControlSocketLayer::ControlSocketLayer(
    scoped_refptr<base::SequencedTaskRunner> runner,
    LineCallback on_line,
    ClosedCallback on_closed)
    : runner_(std::move(runner)),
      on_line_(std::move(on_line)),
      on_closed_(std::move(on_closed)) {}

ControlSocketLayer::~ControlSocketLayer() = default;

void ControlSocketLayer::Start(base::ScopedFD listen_fd,
                               base::FilePath socket_path,
                               dev_t device,
                               ino_t inode) {
  runner_->PostTask(FROM_HERE,
                    base::BindOnce(&ControlSocketLayer::StartOnSequence,
                                   base::WrapRefCounted(this),
                                   std::move(listen_fd),
                                   std::move(socket_path), device, inode));
}

void ControlSocketLayer::Send(int64_t connection_id,
                              std::string payload,
                              bool close_after) {
  runner_->PostTask(FROM_HERE,
                    base::BindOnce(&ControlSocketLayer::SendOnSequence,
                                   base::WrapRefCounted(this), connection_id,
                                   std::move(payload), close_after));
}

void ControlSocketLayer::CloseAllClients() {
  runner_->PostTask(
      FROM_HERE, base::BindOnce(&ControlSocketLayer::CloseAllClientsOnSequence,
                                base::WrapRefCounted(this)));
}

void ControlSocketLayer::CloseClientById(int64_t connection_id) {
  runner_->PostTask(FROM_HERE,
                    base::BindOnce(&ControlSocketLayer::CloseClient,
                                   base::WrapRefCounted(this), connection_id));
}

void ControlSocketLayer::Shutdown() {
  runner_->PostTask(
      FROM_HERE, base::BindOnce(&ControlSocketLayer::ShutdownOnSequence,
                                base::WrapRefCounted(this)));
}

void ControlSocketLayer::StartOnSequence(base::ScopedFD listen_fd,
                                         base::FilePath socket_path,
                                         dev_t device,
                                         ino_t inode) {
  listen_fd_ = std::move(listen_fd);
  socket_path_ = std::move(socket_path);
  device_ = device;
  inode_ = inode;
  // The controller is owned here, so the callback cannot outlive the layer.
  accept_watch_ = base::FileDescriptorWatcher::WatchReadable(
      listen_fd_.get(), base::BindRepeating(&ControlSocketLayer::AcceptReady,
                                            base::Unretained(this)));
}

void ControlSocketLayer::CloseAllClientsOnSequence() {
  while (!clients_.empty()) {
    CloseClient(clients_.begin()->first);
  }
}

void ControlSocketLayer::ShutdownOnSequence() {
  accept_watch_.reset();
  CloseAllClientsOnSequence();
  listen_fd_.reset();
  RemoveSocketFileIfOwned(socket_path_, device_, inode_);
}

void ControlSocketLayer::AcceptReady() {
  while (true) {
    const int fd = accept(listen_fd_.get(), nullptr, nullptr);
    if (fd < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }
      LOG(WARNING) << "control: accept failed: " << std::strerror(errno);
      return;
    }

    base::ScopedFD accepted(fd);
    if (!PeerHasSameUid(fd)) {
      LOG(WARNING) << "control: rejected a connection from another user";
      continue;
    }
    if (clients_.size() >= static_cast<size_t>(kMaxClients)) {
      const std::string line = SerializeResponse(
          MakeErrorResponse(ErrorCode::kRateLimited, "too many clients"));
      WriteBytes(fd, line.data(), line.size());
      continue;
    }

    base::SetNonBlocking(fd);
    base::SetCloseOnExec(fd);
#if BUILDFLAG(IS_MAC)
    int no_sigpipe = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
#endif

    const int64_t connection_id = NextConnectionId();
    auto client = std::make_unique<Client>();
    client->id = connection_id;
    client->fd = std::move(accepted);
    Client& stored = *client;
    clients_.emplace(connection_id, std::move(client));
    stored.read_watch = base::FileDescriptorWatcher::WatchReadable(
        stored.fd.get(), base::BindRepeating(&ControlSocketLayer::ReadReady,
                                             base::Unretained(this),
                                             connection_id));
  }
}

void ControlSocketLayer::ReadReady(int64_t connection_id) {
  Client* client = FindClient(connection_id);
  if (!client) {
    return;
  }

  char buffer[4096];
  while (true) {
    const ssize_t read_bytes = read(client->fd.get(), buffer, sizeof(buffer));
    if (read_bytes > 0) {
      client->input.append(buffer, static_cast<size_t>(read_bytes));
      // Complete lines leave the buffer as soon as it would outgrow one frame,
      // so many small requests cannot grow it either; what stays is one
      // unfinished line, and that may not exceed a frame.
      if (client->input.size() > kMaxMessageBytes) {
        ProcessInput(*client);
        client = FindClient(connection_id);
        if (!client) {
          return;
        }
        if (client->input.size() > kMaxMessageBytes) {
          RejectOversizedFrame(connection_id);
          return;
        }
      }
      continue;
    }
    if (read_bytes == 0) {
      CloseClient(connection_id);
      return;
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      break;
    }
    CloseClient(connection_id);
    return;
  }

  ProcessInput(*client);
}

void ControlSocketLayer::ProcessInput(Client& client) {
  size_t newline = client.input.find('\n');
  while (newline != std::string::npos) {
    std::string line = client.input.substr(0, newline);
    client.input.erase(0, newline + 1);
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.size() > kMaxMessageBytes) {
      RejectOversizedFrame(client.id);
      return;
    }
    if (on_line_) {
      on_line_.Run(client.id, std::move(line));
    }
    newline = client.input.find('\n');
  }
}

void ControlSocketLayer::SendOnSequence(int64_t connection_id,
                                        std::string payload,
                                        bool close_after) {
  Client* client = FindClient(connection_id);
  if (!client) {
    return;
  }
  client->output.append(payload);
  if (close_after) {
    client->close_after_flush = true;
  }
  if (client->output.size() > kMaxOutboundBytes) {
    CloseClient(connection_id);
    return;
  }
  FlushOutput(*client);
}

void ControlSocketLayer::RejectOversizedFrame(int64_t connection_id) {
  SendOnSequence(connection_id,
                 SerializeResponse(MakeErrorResponse(
                     ErrorCode::kMessageTooLarge,
                     "message exceeds the protocol size limit")),
                 true);
}

void ControlSocketLayer::FlushOutput(Client& client) {
  while (!client.output.empty()) {
    const ssize_t written =
        WriteBytes(client.fd.get(), client.output.data(), client.output.size());
    if (written > 0) {
      client.output.erase(0, static_cast<size_t>(written));
      continue;
    }
    if (written < 0 && errno == EINTR) {
      continue;
    }
    if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (!client.write_watch) {
        client.write_watch = base::FileDescriptorWatcher::WatchWritable(
            client.fd.get(),
            base::BindRepeating(&ControlSocketLayer::WriteReady,
                                base::Unretained(this), client.id));
      }
      return;
    }
    CloseClient(client.id);
    return;
  }

  client.write_watch.reset();
  if (client.close_after_flush) {
    CloseClient(client.id);
  }
}

void ControlSocketLayer::WriteReady(int64_t connection_id) {
  Client* client = FindClient(connection_id);
  if (!client) {
    return;
  }
  client->write_watch.reset();
  FlushOutput(*client);
}

void ControlSocketLayer::CloseClient(int64_t connection_id) {
  auto entry = clients_.find(connection_id);
  if (entry == clients_.end()) {
    return;
  }
  entry->second->read_watch.reset();
  entry->second->write_watch.reset();
  entry->second->fd.reset();
  clients_.erase(entry);
  if (on_closed_) {
    on_closed_.Run(connection_id);
  }
}

ControlSocketLayer::Client* ControlSocketLayer::FindClient(int64_t id) {
  auto entry = clients_.find(id);
  return entry == clients_.end() ? nullptr : entry->second.get();
}

#endif  // BUILDFLAG(IS_POSIX)

const char* ErrorCodeToString(ErrorCode code) {
  switch (code) {
    case ErrorCode::kParseError:
      return "parse_error";
    case ErrorCode::kInvalidRequest:
      return "invalid_request";
    case ErrorCode::kMethodNotFound:
      return "method_not_found";
    case ErrorCode::kInvalidParams:
      return "invalid_params";
    case ErrorCode::kUnauthorized:
      return "unauthorized";
    case ErrorCode::kScopeDenied:
      return "scope_denied";
    case ErrorCode::kNotFound:
      return "not_found";
    case ErrorCode::kConflict:
      return "conflict";
    case ErrorCode::kUnsupported:
      return "unsupported";
    case ErrorCode::kMessageTooLarge:
      return "message_too_large";
    case ErrorCode::kRateLimited:
      return "rate_limited";
    case ErrorCode::kJobFailed:
      return "job_failed";
    case ErrorCode::kInternal:
      return "internal";
    case ErrorCode::kNotAllowed:
      return "not_allowed";
    case ErrorCode::kSplitLimit:
      return "split_limit";
    case ErrorCode::kPackageRejected:
      return "package_rejected";
  }
  return "internal";
}

std::optional<ErrorCode> ErrorCodeFromString(std::string_view name) {
  for (ErrorCode code :
       {ErrorCode::kParseError, ErrorCode::kInvalidRequest,
        ErrorCode::kMethodNotFound, ErrorCode::kInvalidParams,
        ErrorCode::kUnauthorized, ErrorCode::kScopeDenied, ErrorCode::kNotFound,
        ErrorCode::kConflict, ErrorCode::kUnsupported,
        ErrorCode::kMessageTooLarge, ErrorCode::kRateLimited,
        ErrorCode::kJobFailed, ErrorCode::kInternal, ErrorCode::kNotAllowed,
        ErrorCode::kSplitLimit, ErrorCode::kPackageRejected}) {
    if (name == ErrorCodeToString(code)) {
      return code;
    }
  }
  return std::nullopt;
}

const char* ScopeToString(Scope scope) {
  switch (scope) {
    case Scope::kReadStructure:
      return "read_structure";
    case Scope::kReadContent:
      return "read_content";
    case Scope::kPageScript:
      return "page_script";
    case Scope::kControl:
      return "control";
    case Scope::kManage:
      return "manage";
    case Scope::kAdmin:
      return "admin";
    case Scope::kReadPrivate:
      return "read_private";
  }
  return "";
}

std::optional<Scope> ScopeFromString(std::string_view name) {
  for (Scope scope :
       {Scope::kReadStructure, Scope::kReadContent, Scope::kPageScript,
        Scope::kControl, Scope::kManage, Scope::kAdmin, Scope::kReadPrivate}) {
    if (name == ScopeToString(scope)) {
      return scope;
    }
  }
  return std::nullopt;
}

ScopeSet::ScopeSet(std::initializer_list<Scope> scopes) {
  for (Scope scope : scopes) {
    Add(scope);
  }
}

ScopeSet::ScopeSet(base::span<const Scope> scopes) {
  for (Scope scope : scopes) {
    Add(scope);
  }
}

bool ScopeSet::Has(Scope scope) const {
  return (bits_ & ScopeBit(scope)) != 0;
}

ScopeSet& ScopeSet::Add(Scope scope) {
  bits_ |= ScopeBit(scope);
  return *this;
}

ScopeSet& ScopeSet::Remove(Scope scope) {
  bits_ &= ~ScopeBit(scope);
  return *this;
}

std::vector<Scope> ScopeSet::ToVector() const {
  std::vector<Scope> scopes;
  for (Scope scope :
       {Scope::kReadStructure, Scope::kReadContent, Scope::kPageScript,
        Scope::kControl, Scope::kManage, Scope::kAdmin, Scope::kReadPrivate}) {
    if (Has(scope)) {
      scopes.push_back(scope);
    }
  }
  return scopes;
}

Response Response::Clone() const {
  Response copy;
  copy.id = id;
  copy.ok = ok;
  copy.is_mutation = is_mutation;
  copy.payload = payload.Clone();
  copy.revision = revision;
  copy.error = error;
  copy.message = message;
  copy.data = data.Clone();
  return copy;
}

RequestParseResult ParseRequest(std::string_view line) {
  RequestParseResult result;
  if (line.size() > kMaxMessageBytes) {
    result.error = ErrorCode::kMessageTooLarge;
    result.message = "message exceeds the protocol size limit";
    return result;
  }

  base::JSONReader::Result parsed =
      base::JSONReader::ReadAndReturnValueWithError(line, base::JSON_PARSE_RFC);
  if (!parsed.has_value()) {
    result.error = ErrorCode::kParseError;
    result.message = "message is not valid JSON: " + parsed.error().message;
    return result;
  }
  if (!parsed->is_dict()) {
    result.error = ErrorCode::kInvalidRequest;
    result.message = "message must be a JSON object";
    return result;
  }

  const base::DictValue& message = parsed->GetDict();
  if (const base::Value* id_value = message.Find("id")) {
    if (!id_value->is_int()) {
      result.error = ErrorCode::kInvalidRequest;
      result.message = "id must be an integer";
      return result;
    }
    result.id = id_value->GetInt();
  }

  const base::Value* method_value = message.Find("method");
  const std::string* method =
      method_value ? method_value->GetIfString() : nullptr;
  if (!method || method->empty()) {
    result.error = ErrorCode::kInvalidRequest;
    result.message = "method must be a non-empty string";
    return result;
  }

  Request request;
  request.id = result.id;
  request.method = *method;

  if (const base::Value* params = message.Find("params")) {
    if (!params->is_dict()) {
      result.error = ErrorCode::kInvalidParams;
      result.message = "params must be a JSON object";
      return result;
    }
    request.params = params->GetDict().Clone();
  }

  if (const base::Value* request_id_value = message.Find("request_id")) {
    const std::string* request_id = request_id_value->GetIfString();
    if (!request_id || request_id->empty() ||
        request_id->size() > kMaxRequestIdLength) {
      result.error = ErrorCode::kInvalidParams;
      result.message =
          "request_id must be a string of 1 to 128 characters";
      return result;
    }
    request.request_id = *request_id;
  }

  result.ok = true;
  result.request = std::move(request);
  return result;
}

std::string SerializeResponse(const Response& response) {
  base::DictValue message;
  message.Set("jsonrpc", "2.0");
  if (response.id.has_value()) {
    message.Set("id", *response.id);
  }
  message.Set("ok", response.ok);

  if (response.ok) {
    message.Set(response.is_mutation ? "changed" : "result",
                response.payload.Clone());
    if (response.revision.has_value()) {
      message.Set("revision", *response.revision);
    }
  } else {
    base::DictValue error;
    error.Set("code",
              ErrorCodeToString(response.error.value_or(ErrorCode::kInternal)));
    error.Set("message", response.message);
    if (!response.data.empty()) {
      error.Set("data", response.data.Clone());
    }
    message.Set("error", std::move(error));
  }

  std::string line = base::WriteJson(message).value_or(std::string());
  if (line.empty()) {
    return kEncodingFallback;
  }
  line.push_back('\n');
  return line;
}

std::string SerializeNotification(const Notification& notification) {
  base::DictValue message;
  message.Set("jsonrpc", "2.0");
  message.Set("method", notification.method);
  message.Set("params", notification.params.Clone());

  std::string line = base::WriteJson(message).value_or(std::string());
  if (line.empty()) {
    return kEncodingFallback;
  }
  line.push_back('\n');
  return line;
}

Response MakeErrorResponse(ErrorCode code, std::string message) {
  Response response;
  response.ok = false;
  response.error = code;
  response.message = std::move(message);
  return response;
}

IdempotencyCache::IdempotencyCache(size_t capacity) : capacity_(capacity) {}

IdempotencyCache::IdempotencyCache(IdempotencyCache&&) = default;
IdempotencyCache& IdempotencyCache::operator=(IdempotencyCache&&) = default;

IdempotencyCache::~IdempotencyCache() = default;

const Response* IdempotencyCache::Lookup(std::string_view request_id) const {
  auto entry = entries_.find(request_id);
  return entry == entries_.end() ? nullptr : &entry->second;
}

void IdempotencyCache::Store(std::string_view request_id,
                             Response response) {
  auto entry = entries_.find(request_id);
  if (entry != entries_.end()) {
    entry->second = std::move(response);
    return;
  }

  while (entries_.size() >= capacity_ && !order_.empty()) {
    entries_.erase(order_.front());
    order_.pop_front();
  }

  std::string key(request_id);
  order_.push_back(key);
  entries_.emplace(std::move(key), std::move(response));
}

void IdempotencyCache::Clear() {
  entries_.clear();
  order_.clear();
}

}  // namespace ahoi::control

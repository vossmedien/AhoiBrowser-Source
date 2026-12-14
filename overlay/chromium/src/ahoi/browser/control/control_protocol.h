// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_PROTOCOL_H_
#define AHOI_BROWSER_CONTROL_CONTROL_PROTOCOL_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/time/time.h"
#include "base/values.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_POSIX)

#include <sys/types.h>

#include "base/files/file_descriptor_watcher_posix.h"
#include "base/files/file_path.h"
#include "base/files/scoped_file.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"

#endif

namespace ahoi::control {

// Ahoi Control Protocol, version 1. The wire format is JSON-RPC 2.0 with one
// object per line (NDJSON) on a per-profile UNIX socket. Every constant here is
// mirrored by schemas/control-tools.json; tests/repository/
// test_control_protocol.py keeps both in sync.
inline constexpr char kProtocol[] = "acp/1";
inline constexpr char kFraming[] = "ndjson";
inline constexpr char kControlSocketFilename[] = "control.sock";
inline constexpr int kSocketFilePermissions = 0600;
inline constexpr int kDirectoryPermissions = 0700;
inline constexpr size_t kMaxMessageBytes = 4u * 1024u * 1024u;
// An outbound queue above this size means the client stopped reading. Closing
// is cheaper than letting one client pin browser memory.
inline constexpr size_t kMaxOutboundBytes = 8u * 1024u * 1024u;
// Accepted connections per profile. Local clients are few; the cap keeps a
// runaway agent from exhausting file descriptors.
inline constexpr int kMaxClients = 8;
inline constexpr int kListenBacklog = 8;
// Per-connection replay cache. Agents retry a handful of mutations, not
// thousands, so a small bound is enough and keeps memory predictable.
inline constexpr size_t kMaxIdempotencyEntries = 128;
inline constexpr size_t kMaxRequestIdLength = 128;
inline constexpr size_t kMinimumTokenLength = 32;
inline constexpr size_t kMaxClientNameLength = 80;

// The only method every connection may call before `session.hello` succeeded.
inline constexpr char kSessionHelloMethod[] = "session.hello";

// Monotone state revision of the profile after a mutation. Revisions are
// assigned by the server, never by a handler, and are never reused.
using Revision = int;
inline constexpr Revision kInitialRevision = 0;

// Stable, documented error catalog. Codes are transport-independent: a client
// can branch on them, while transport failures stay at the socket level.
enum class ErrorCode {
  kParseError,
  kInvalidRequest,
  kMethodNotFound,
  kInvalidParams,
  kUnauthorized,
  kScopeDenied,
  kNotFound,
  kConflict,
  kUnsupported,
  kMessageTooLarge,
  kRateLimited,
  kJobFailed,
  kInternal,
  kNotAllowed,
  kSplitLimit,
  kPackageRejected,
};

const char* ErrorCodeToString(ErrorCode code);
std::optional<ErrorCode> ErrorCodeFromString(std::string_view name);

// Permissions a token carries. `read_structure` is the default for a new token;
// every other scope is an explicit opt-in in the settings UI. `read_private` is
// a modifier for reading tools (it includes private windows), not a permission
// of its own.
enum class Scope {
  kReadStructure,
  kReadContent,
  kPageScript,
  kControl,
  kManage,
  kAdmin,
  kReadPrivate,
};

const char* ScopeToString(Scope scope);
std::optional<Scope> ScopeFromString(std::string_view name);

// Small value type for the scopes of one token or connection. Bit-based so a
// connection can copy it around without allocation. `read_private` is carried
// next to a reading scope; handlers decide with it whether private windows are
// included.
class ScopeSet {
 public:
  ScopeSet() = default;
  ScopeSet(std::initializer_list<Scope> scopes);
  explicit ScopeSet(base::span<const Scope> scopes);

  bool empty() const { return bits_ == 0; }
  bool Has(Scope scope) const;
  ScopeSet& Add(Scope scope);
  // Clears one scope. The settings page uses it to withdraw a grant; the
  // caller keeps the set non-empty because a token without scopes is unusable.
  ScopeSet& Remove(Scope scope);
  // Canonical catalog order, so serialized scope lists stay stable.
  std::vector<Scope> ToVector() const;
  bool operator==(const ScopeSet& other) const = default;

 private:
  uint32_t bits_ = 0;
};

// One decoded request line. `request_id` is the optional idempotency key a
// client sends as a top-level member next to `method` and `params`; it stays
// out of the tool parameter schemas so those match the published contract.
struct Request {
  std::optional<int> id;
  std::string method;
  base::DictValue params;
  std::optional<std::string> request_id;
};

// One response line. Success carries `result` (read) or `changed` (mutation)
// plus the revision after the change; failure carries the catalog code.
// `DictValue` is move-only, so a response is move-only; use Clone() to replay
// a cached result.
struct Response {
  std::optional<int> id;
  bool ok = false;
  bool is_mutation = false;
  base::DictValue payload;
  std::optional<Revision> revision;
  std::optional<ErrorCode> error;
  std::string message;
  base::DictValue data;

  Response Clone() const;
};

// Server push, emitted as a JSON-RPC notification without an `id`.
struct Notification {
  std::string method;
  base::DictValue params;
};

struct RequestParseResult {
  bool ok = false;
  Request request;
  // Valid when `ok` is false. `id` is echoed when the envelope was readable
  // far enough to identify the request.
  ErrorCode error = ErrorCode::kInvalidRequest;
  std::string message;
  std::optional<int> id;
};

// Parses one NDJSON line. Rejects envelopes that are not JSON objects with a
// string `method`, a dictionary `params`, an integer `id` and a bounded string
// `request_id`.
RequestParseResult ParseRequest(std::string_view line);

// Serializes one response/notification as a single line including the trailing
// newline that frames it.
std::string SerializeResponse(const Response& response);
std::string SerializeNotification(const Notification& notification);

// Convenience for transport-level rejections that never reach a handler.
Response MakeErrorResponse(ErrorCode code, std::string message);

// Bounded, insertion-ordered replay cache. It lives per connection, so a
// request id never leaks across clients, and it is dropped when the connection
// closes.
class IdempotencyCache {
 public:
  explicit IdempotencyCache(size_t capacity = kMaxIdempotencyEntries);
  IdempotencyCache(IdempotencyCache&&);
  IdempotencyCache& operator=(IdempotencyCache&&);
  IdempotencyCache(const IdempotencyCache&) = delete;
  IdempotencyCache& operator=(const IdempotencyCache&) = delete;
  ~IdempotencyCache();

  // Returns the stored response for `request_id`, or null. The pointer stays
  // valid until the next Store()/Clear() on the same cache.
  const Response* Lookup(std::string_view request_id) const;
  // Stores (or replaces) the response and evicts the oldest entry once the
  // capacity is exceeded.
  void Store(std::string_view request_id, Response response);
  void Clear();
  size_t size() const { return entries_.size(); }

 private:
  size_t capacity_;
  std::deque<std::string> order_;
  std::map<std::string, Response, std::less<>> entries_;
};

// A connection id for this process. Ids are never reused, not even by a socket
// layer started later, so an answer that outlives its connection can only ever
// miss; it cannot reach a newer client.
int64_t NextConnectionId();

#if BUILDFLAG(IS_POSIX)

// A bound UNIX-domain socket plus the identity of the file that was created, so
// shutdown removes exactly this socket and never a replacement.
struct ControlListenSocket {
  base::ScopedFD fd;
  dev_t device = 0;
  ino_t inode = 0;
};

// Creates the listening socket at `socket_path` with mode 0600 inside a 0700
// directory. Returns an invalid descriptor and fills `error` on failure; never
// deletes a pre-existing path it did not create.
ControlListenSocket CreateControlListenSocket(const base::FilePath& socket_path,
                                              std::string* error);

class ControlSocketLayer
    : public base::RefCountedThreadSafe<ControlSocketLayer> {
 public:
  using LineCallback = base::RepeatingCallback<void(int64_t, std::string)>;
  using ClosedCallback = base::RepeatingCallback<void(int64_t)>;

  ControlSocketLayer(scoped_refptr<base::SequencedTaskRunner> runner,
                     LineCallback on_line,
                     ClosedCallback on_closed);

  void Start(base::ScopedFD listen_fd,
             base::FilePath socket_path,
             dev_t device,
             ino_t inode);
  void Send(int64_t connection_id, std::string payload, bool close_after);
  // Drops every connection but keeps the listener open. Used when a token is
  // revoked or rotated.
  void CloseAllClients();
  // Drops one connection, e.g. when the sidebar indicator stops one client.
  void CloseClientById(int64_t connection_id);
  void Shutdown();

 private:
  friend class base::RefCountedThreadSafe<ControlSocketLayer>;
  ~ControlSocketLayer();

  struct Client {
    int64_t id = 0;
    base::ScopedFD fd;
    std::string input;
    std::string output;
    std::unique_ptr<base::FileDescriptorWatcher::Controller> read_watch;
    std::unique_ptr<base::FileDescriptorWatcher::Controller> write_watch;
    bool close_after_flush = false;
  };

  void StartOnSequence(base::ScopedFD listen_fd,
                       base::FilePath socket_path,
                       dev_t device,
                       ino_t inode);
  void ShutdownOnSequence();
  void CloseAllClientsOnSequence();
  void SendOnSequence(int64_t connection_id,
                      std::string payload,
                      bool close_after);
  void AcceptReady();
  void ReadReady(int64_t connection_id);
  void WriteReady(int64_t connection_id);
  void CloseClient(int64_t connection_id);
  void RejectOversizedFrame(int64_t connection_id);
  void FlushOutput(Client& client);
  void ProcessInput(Client& client);
  Client* FindClient(int64_t connection_id);

  const scoped_refptr<base::SequencedTaskRunner> runner_;
  const LineCallback on_line_;
  const ClosedCallback on_closed_;
  base::ScopedFD listen_fd_;
  base::FilePath socket_path_;
  dev_t device_ = 0;
  ino_t inode_ = 0;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> accept_watch_;
  std::map<int64_t, std::unique_ptr<Client>> clients_;
};

#endif  // BUILDFLAG(IS_POSIX)

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_PROTOCOL_H_

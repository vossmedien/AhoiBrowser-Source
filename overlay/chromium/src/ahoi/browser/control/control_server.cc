// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_server.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_server_core.h"
#include "ahoi/browser/control/control_text.h"
#include "ahoi/browser/control/handlers/event_bridge.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"

namespace ahoi::control {

// Dispatch table, authenticated connections and the profile revision.
namespace {

// Blocks on the file system. An invalid descriptor means it failed and logged.
ControlListenSocket CreateSocket(const base::FilePath& socket_path) {
  std::string error;
  ControlListenSocket listening =
      CreateControlListenSocket(socket_path, &error);
  if (!listening.fd.is_valid()) {
    LOG(ERROR) << "control: " << error;
  }
  return listening;
}

}  // namespace

ControlServer::Core::Core(PrefService* prefs,
                          base::FilePath profile_path,
                          std::string product_version,
                          std::string chromium_version)
    : prefs_(prefs),
      profile_path_(std::move(profile_path)),
      socket_path_(ControlSocketPath(profile_path_)),
      product_version_(std::move(product_version)),
      chromium_version_(std::move(chromium_version)),
      ui_runner_(base::SequencedTaskRunner::GetCurrentDefault()),
      audit_(std::make_unique<ControlAuditLog>(profile_path_)) {}

ControlServer::Core::~Core() = default;

ControlServer::Core::DeferredCall::DeferredCall() = default;
ControlServer::Core::DeferredCall::DeferredCall(DeferredCall&&) = default;
ControlServer::Core::DeferredCall& ControlServer::Core::DeferredCall::operator=(
    DeferredCall&&) = default;
ControlServer::Core::DeferredCall::~DeferredCall() = default;

void ControlServer::Core::SetMethods(std::vector<MethodSpec> methods) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  methods_.clear();
  for (MethodSpec& spec : methods) {
    if (spec.method.empty() || spec.method == kSessionHelloMethod) {
      LOG(WARNING) << "control: ignoring reserved method " << spec.method;
      continue;
    }
    std::string name = spec.method;
    methods_.insert_or_assign(std::move(name), std::move(spec));
  }
}

bool ControlServer::Core::Start() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (layer_) {
    return true;
  }
  // No pref, no socket: the control surface stays invisible until enabled. A
  // background start owns the path until it reports.
  if (!prefs_ || !IsControlEnabled(*prefs_) || creating_socket_) {
    return false;
  }

  ControlListenSocket listening = CreateSocket(socket_path_);
  if (!listening.fd.is_valid()) {
    return false;
  }
  ListenOn(std::move(listening));
  return true;
}

void ControlServer::Core::StartInBackground() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (layer_ || !prefs_ || !IsControlEnabled(*prefs_)) {
    return;
  }
  socket_wanted_ = true;
  if (creating_socket_) {
    return;
  }
  creating_socket_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&CreateSocket, socket_path_),
      base::BindOnce(&Core::OnSocketCreated, weak_factory_.GetWeakPtr()));
}

void ControlServer::Core::OnSocketCreated(ControlListenSocket listening) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  creating_socket_ = false;
  if (!listening.fd.is_valid()) {
    return;
  }
  ListenOn(std::move(listening));
  // Stopped or switched off meanwhile; Stop removes the socket the usual way.
  if (!socket_wanted_ || !IsControlEnabled(*prefs_)) {
    Stop();
  }
}

void ControlServer::Core::ListenOn(ControlListenSocket listening) {
  socket_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN});
  layer_ = base::MakeRefCounted<ControlSocketLayer>(
      socket_runner_,
      base::BindRepeating(
          [](scoped_refptr<base::SequencedTaskRunner> ui_runner,
             base::WeakPtr<Core> core, int64_t connection_id,
             std::string line) {
            ui_runner->PostTask(FROM_HERE,
                                base::BindOnce(&Core::OnLine, core,
                                               connection_id, std::move(line)));
          },
          ui_runner_, weak_factory_.GetWeakPtr()),
      base::BindRepeating(
          [](scoped_refptr<base::SequencedTaskRunner> ui_runner,
             base::WeakPtr<Core> core, int64_t connection_id) {
            ui_runner->PostTask(
                FROM_HERE,
                base::BindOnce(&Core::OnConnectionClosed, core,
                               connection_id));
          },
          ui_runner_, weak_factory_.GetWeakPtr()));
  layer_->Start(std::move(listening.fd), socket_path_, listening.device,
                 listening.inode);
}

void ControlServer::Core::DisconnectAllClients() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  connections_.clear();
  batches_.clear();
  if (layer_) {
    layer_->CloseAllClients();
  }
}

void ControlServer::Core::DisconnectClient(int64_t connection_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The state goes first, so not even an answer already on its way reaches
  // the closed client; the socket layer then reports the close as usual.
  OnConnectionClosed(connection_id);
  if (layer_) {
    layer_->CloseClientById(connection_id);
  }
}

std::vector<ConnectedClient> ControlServer::Core::ConnectedClients() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::vector<ConnectedClient> clients;
  for (const auto& [connection_id, connection] : connections_) {
    if (connection.authenticated) {
      clients.push_back({connection_id, DisplayClientName(connection.client)});
    }
  }
  return clients;
}

void ControlServer::Core::Stop() {
  // Dropping the bridge detaches every observer and subscription.
  events_.reset();
  subscription_by_connection_.clear();
  batches_.clear();
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  socket_wanted_ = false;
  if (layer_) {
    layer_->Shutdown();
    layer_.reset();
  }
  socket_runner_.reset();
  connections_.clear();
}

bool ControlServer::Core::running() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return layer_ != nullptr;
}

int ControlServer::Core::connected_client_count() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return static_cast<int>(
      std::ranges::count_if(connections_, [](const auto& entry) {
        return entry.second.authenticated;
      }));
}

Revision ControlServer::Core::revision() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return revision_;
}

const base::FilePath& ControlServer::Core::socket_path() const {
  return socket_path_;
}

void ControlServer::Core::OnLine(int64_t connection_id, std::string line) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto entry = connections_.find(connection_id);
  if (entry == connections_.end()) {
    entry = connections_.emplace(connection_id, ConnectionState()).first;
  }
  ConnectionState& connection = entry->second;

  RequestParseResult parsed = ParseRequest(line);
  bool close_after = false;
  bool deferred = false;
  Response response;
  if (parsed.ok) {
    response = Dispatch(connection_id, connection, parsed.request, &close_after,
                        &deferred);
  } else {
    response = MakeErrorResponse(parsed.error, parsed.message);
    response.id = parsed.id;
  }

  if (deferred) {
    // The handler answers later; CompleteDeferred audits and sends.
    return;
  }
  RecordAudit(connection, parsed, response);
  if (layer_) {
    layer_->Send(connection_id, SerializeResponse(response), close_after);
  }
}

void ControlServer::Core::CompleteDeferred(DeferredCall call,
                                           ControlResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Response response;
  response.id = call.request_id;
  response.is_mutation = call.mutates_state;
  response.ok = result.ok;
  response.payload = std::move(result.value);
  if (!result.ok) {
    response.error =
        ErrorCodeFromString(result.error_code).value_or(ErrorCode::kInternal);
    response.message = std::move(result.error_message);
  }
  if (call.mutates_state && response.ok) {
    // The mutation already happened, so the revision advances even when the
    // client that asked for it is gone.
    response.revision = NextRevision();
  }

  std::vector<std::optional<int>> retries;
  auto entry = connections_.find(call.connection_id);
  // Only a mutation is ever looked up, and a read can be a screenshot of
  // several MiB, so only a mutation is kept.
  if (entry != connections_.end() && call.idempotency_key.has_value() &&
      call.mutates_state) {
    ConnectionState& connection = entry->second;
    connection.idempotency.Store(*call.idempotency_key, response.Clone());
    if (auto running = connection.running.find(*call.idempotency_key);
        running != connection.running.end()) {
      retries = std::move(running->second);
      connection.running.erase(running);
    }
  }

  // AC-12: every call is audited, including one that completes after its
  // client disconnected. The scope check already passed before the handler ran.
  AuditRecord record;
  record.time = base::Time::Now();
  record.client = std::move(call.client);
  record.method = call.method;
  record.params = std::move(call.param_names);
  record.scope_result = "ok";
  record.revision = response.revision.value_or(revision_);
  if (response.error.has_value()) {
    record.error = ErrorCodeToString(*response.error);
  }
  for (size_t i = 0; i < retries.size(); ++i) {
    audit_->Record(record);
  }
  audit_->Record(std::move(record));

  if (call.sink) {
    std::move(call.sink).Run(std::move(response));
    return;
  }
  if (entry == connections_.end() || !layer_) {
    // Nothing to send; the record above is the durable outcome.
    return;
  }
  for (const std::optional<int>& retry : retries) {
    Response replay = response.Clone();
    replay.id = retry;
    layer_->Send(call.connection_id, SerializeResponse(replay),
                 /*close_after=*/false);
  }
  layer_->Send(call.connection_id, SerializeResponse(response),
               /*close_after=*/false);
}

ControlResult ControlServer::Core::SubscribeEvents(
    int64_t connection_id,
    BrowserWindowInterface* browser,
    SessionBridge* session_bridge,
    std::vector<std::string> names,
    EventSubscriptionOptions options) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!browser || !session_bridge) {
    return ControlResult::Error(
        "unsupported", "this window cannot be observed for events");
  }
  if (!events_) {
    // A WeakPtr-bound callback cannot return a value: Chromium would silently
    // hand EventBridge the default Revision after shutdown. Keep the explicit
    // fallback in a lambda so the bridge always sees the documented initial
    // revision instead of an implicit one.
    events_ = std::make_unique<EventBridge>(base::BindRepeating(
        [](base::WeakPtr<Core> core) -> Revision {
          return core ? core->revision() : kInitialRevision;
        },
        weak_factory_.GetWeakPtr()));
  }
  // Idempotent for an already observed window; observes an additional one.
  // `ResolveWindow` may hand over the endpoint profile's off-the-record window,
  // but one bridge serves exactly one profile. A refused start must not answer
  // `subscribed`: the subscription would stay silent for its whole lifetime.
  if (!events_->Start(browser->GetTabStripModel(), session_bridge, browser)) {
    return ControlResult::Error("conflict",
                                "the window belongs to another profile");
  }

  // The schema models one subscription per connection: a second subscribe
  // replaces the first instead of leaking a handle the client cannot name.
  auto existing = subscription_by_connection_.find(connection_id);
  if (existing != subscription_by_connection_.end()) {
    events_->Unsubscribe(existing->second);
    subscription_by_connection_.erase(existing);
  }

  ControlResult result = events_->Subscribe(
      std::move(names), options,
      base::BindRepeating(&ControlServer::Core::DeliverEvent,
                          weak_factory_.GetWeakPtr(), connection_id));
  if (!result.ok) {
    return result;
  }
  const std::optional<int> id = result.value.FindInt("subscriptionId");
  if (!id) {
    return ControlResult::Error("internal",
                                "the event bridge returned no subscription");
  }
  subscription_by_connection_[connection_id] = *id;
  // The schema publishes `subscribed` only; the handle stays server-side.
  result.value.Remove("subscriptionId");
  return result;
}

ControlResult ControlServer::Core::UnsubscribeEvents(
    int64_t connection_id,
    std::vector<std::string> names) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto entry = subscription_by_connection_.find(connection_id);
  if (!events_ || entry == subscription_by_connection_.end()) {
    return ControlResult::Error("not_found", "no event subscription exists");
  }
  ControlResult result = events_->Unsubscribe(entry->second, std::move(names));
  if (!result.ok) {
    return result;
  }
  const base::ListValue* remaining = result.value.FindList("subscribed");
  if (!remaining || remaining->empty()) {
    subscription_by_connection_.erase(entry);
  }
  return result;
}

void ControlServer::Core::DeliverEvent(int64_t connection_id,
                                       const Notification& notification) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!layer_ || connections_.find(connection_id) == connections_.end()) {
    return;
  }
  layer_->Send(connection_id, SerializeNotification(notification),
               /*close_after=*/false);
}

void ControlServer::Core::OnConnectionClosed(int64_t connection_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // AC-30: a subscription never outlives its connection.
  auto entry = subscription_by_connection_.find(connection_id);
  if (entry != subscription_by_connection_.end()) {
    if (events_) {
      events_->Unsubscribe(entry->second);
    }
    subscription_by_connection_.erase(entry);
  }
  std::erase_if(batches_, [connection_id](const auto& batch) {
    return batch.second.connection_id == connection_id;
  });
  connections_.erase(connection_id);
}

// Every call is audited, including reads and rejections. Parameter values never
// reach the log, only their names.
void ControlServer::Core::RecordAudit(const ConnectionState& connection,
                                      const RequestParseResult& parsed,
                                      const Response& response) {
  AuditRecord record;
  record.time = base::Time::Now();
  record.client = connection.client;
  if (parsed.ok) {
    if (record.client.empty()) {
      const std::string* claimed = parsed.request.params.FindString("client");
      record.client = claimed ? *claimed : std::string();
    }
    record.method = parsed.request.method;
    for (const auto entry : parsed.request.params) {
      record.params.push_back(entry.first);
    }
  } else {
    record.method = "-";
  }

  if (!parsed.ok || response.error == ErrorCode::kMethodNotFound ||
      response.error == ErrorCode::kConflict) {
    record.scope_result = "not_checked";
  } else if (response.ok) {
    record.scope_result = "ok";
  } else if (response.error == ErrorCode::kScopeDenied) {
    record.scope_result = "scope_denied";
  } else if (response.error == ErrorCode::kUnauthorized) {
    record.scope_result = "unauthorized";
  } else {
    // The scope check passed; the call failed for another reason.
    record.scope_result = "ok";
  }
  record.revision = response.revision.value_or(revision_);
  if (response.error.has_value()) {
    record.error = ErrorCodeToString(*response.error);
  }
  audit_->Record(std::move(record));
}

Response ControlServer::Core::Dispatch(int64_t connection_id,
                                       ConnectionState& connection,
                                       const Request& request,
                                       bool* close_after,
                                       bool* deferred,
                                       StepSink sink) {
  if (request.method == kSessionHelloMethod) {
    return HandleHello(connection, request, close_after);
  }

  Response response;
  response.id = request.id;

  if (!connection.authenticated) {
    // Anything before a successful hello closes the connection.
    *close_after = true;
    response.error = ErrorCode::kUnauthorized;
    response.message = "session.hello is required before any other method";
    return response;
  }

  // Revocation and rotation take effect immediately: the connection's scopes
  // follow the stored record, and a removed record closes the connection.
  std::optional<ControlToken> token =
      prefs_ ? GetControlToken(*prefs_, connection.token_id) : std::nullopt;
  if (!token) {
    *close_after = true;
    response.error = ErrorCode::kUnauthorized;
    response.message = "the token is no longer valid";
    return response;
  }
  connection.scopes = token->scopes;

  // A batch is answered once all its steps ran; each step comes back through
  // this function with a sink. ParseBatchRequest() refuses nested batches.
  if (request.method == kBatchMethod && !sink) {
    return StartBatch(connection_id, request, deferred);
  }

  auto method = methods_.find(request.method);
  if (method == methods_.end()) {
    response.error = ErrorCode::kMethodNotFound;
    response.message = "unknown method";
    response.data.Set("method", request.method);
    return response;
  }
  const MethodSpec& spec = method->second;

  if (spec.required_scope && !connection.scopes.Has(*spec.required_scope)) {
    response.error = ErrorCode::kScopeDenied;
    response.message = "the token does not grant the required scope";
    response.data.Set("requiredScope", ScopeToString(*spec.required_scope));
    return response;
  }

  const base::Value* write_argument =
      spec.mutating_param.empty() ? nullptr
                                  : request.params.Find(spec.mutating_param);
  const bool mutates =
      spec.mutates_state && (spec.mutating_param.empty() ||
                             (write_argument && !write_argument->is_none()));

  // A retried mutation returns the original outcome and is not executed again.
  // Batch steps carry no request_id (ParseBatchRequest), so they never join.
  if (mutates && request.request_id.has_value()) {
    if (const Response* cached =
            connection.idempotency.Lookup(*request.request_id)) {
      Response replay = cached->Clone();
      replay.id = request.id;
      return replay;
    }
    // Still running: the retry waits for that answer instead of a second effect.
    if (auto running = connection.running.find(*request.request_id);
        running != connection.running.end()) {
      running->second.push_back(request.id);
      *deferred = true;
      return Response();
    }
  }

  ClientContext context;
  context.client = connection.client;
  context.token_id = connection.token_id;
  context.scopes = connection.scopes;
  context.connection_id = connection_id;

  if (spec.deferred_handler) {
    // The service answers asynchronously; CompleteDeferred sends the response.
    DeferredCall call;
    call.connection_id = connection_id;
    call.client = connection.client;
    call.method = spec.method;
    for (const auto entry : request.params) {
      call.param_names.push_back(entry.first);
    }
    call.request_id = request.id;
    call.idempotency_key = request.request_id;
    call.mutates_state = mutates;
    call.sink = std::move(sink);
    if (mutates && request.request_id.has_value()) {
      connection.running.try_emplace(*request.request_id);
    }
    *deferred = true;
    spec.deferred_handler.Run(
        context, request.params,
        base::BindOnce(&ControlServer::Core::CompleteDeferred,
                       weak_factory_.GetWeakPtr(), std::move(call)));
    return Response();
  }

  ControlResult result = spec.handler.Run(context, request.params);
  response.id = request.id;
  response.is_mutation = mutates;
  response.ok = result.ok;
  response.payload = std::move(result.value);
  if (!result.ok) {
    response.error =
        ErrorCodeFromString(result.error_code).value_or(ErrorCode::kInternal);
    response.message = std::move(result.error_message);
  }

  if (mutates) {
    if (response.ok) {
      response.revision = NextRevision();
    }
    if (request.request_id.has_value()) {
      connection.idempotency.Store(*request.request_id, response.Clone());
    }
  } else if (spec.mutates_state && response.ok) {
    // The read form of a tool that also writes: the contract publishes the
    // revision, and reading must not advance it.
    response.revision = revision_;
  }
  return response;
}

Response ControlServer::Core::HandleHello(ConnectionState& connection,
                                          const Request& request,
                                          bool* close_after) {
  Response response;
  response.id = request.id;

  if (connection.authenticated) {
    response.error = ErrorCode::kConflict;
    response.message = "the connection is already authenticated";
    return response;
  }

  const std::string* token = request.params.FindString("token");
  const std::string* client = request.params.FindString("client");
  if (!token || token->size() < kMinimumTokenLength) {
    response.error = ErrorCode::kInvalidParams;
    response.message = "token must be a string of at least 32 characters";
    return response;
  }
  if (!client || client->empty() || client->size() > kMaxClientNameLength) {
    response.error = ErrorCode::kInvalidParams;
    response.message = "client must be a string of 1 to 80 characters";
    return response;
  }

  if (!prefs_ || !IsControlEnabled(*prefs_)) {
    *close_after = true;
    response = MakeErrorResponse(ErrorCode::kUnauthorized,
                                 "the control surface is disabled");
    response.id = request.id;
    return response;
  }
  std::optional<ControlToken> matched =
      AuthenticateControlToken(*prefs_, *token);
  if (!matched) {
    *close_after = true;
    response = MakeErrorResponse(ErrorCode::kUnauthorized, "invalid token");
    response.id = request.id;
    return response;
  }

  connection.authenticated = true;
  connection.client = *client;
  connection.token_id = matched->id;
  connection.scopes = matched->scopes;

  response.ok = true;
  response.payload.Set("protocol", kProtocol);
  response.payload.Set("product", product_version_);
  response.payload.Set("chromium", chromium_version_);
  response.payload.Set("profilePath", profile_path_.AsUTF8Unsafe());
  base::ListValue scopes;
  for (Scope scope : matched->scopes.ToVector()) {
    scopes.Append(ScopeToString(scope));
  }
  response.payload.Set("scopes", std::move(scopes));
  response.payload.Set("revision", revision_);
  return response;
}

Revision ControlServer::Core::NextRevision() {
  return ++revision_;
}

ControlServer::ControlServer(PrefService* prefs,
                             base::FilePath profile_path,
                             std::string product_version,
                             std::string chromium_version)
    : core_(std::make_unique<Core>(prefs, std::move(profile_path),
                                   std::move(product_version),
                                   std::move(chromium_version))) {}

ControlServer::~ControlServer() { core_->Stop(); }

void ControlServer::SetMethods(std::vector<MethodSpec> methods) {
  core_->SetMethods(std::move(methods));
}

bool ControlServer::Start() { return core_->Start(); }

void ControlServer::StartInBackground() { core_->StartInBackground(); }

void ControlServer::Stop() { core_->Stop(); }

ControlResult ControlServer::SubscribeEvents(
    int64_t connection_id,
    BrowserWindowInterface* browser,
    SessionBridge* session_bridge,
    std::vector<std::string> names,
    EventSubscriptionOptions options) {
  return core_->SubscribeEvents(connection_id, browser, session_bridge,
                                std::move(names), options);
}

ControlResult ControlServer::UnsubscribeEvents(
    int64_t connection_id,
    std::vector<std::string> names) {
  return core_->UnsubscribeEvents(connection_id,
                                  std::move(names));
}

void ControlServer::DisconnectAllClients() {
  core_->DisconnectAllClients();
}

void ControlServer::DisconnectClient(int64_t connection_id) {
  core_->DisconnectClient(connection_id);
}

std::vector<ConnectedClient> ControlServer::ConnectedClients() const {
  return core_->ConnectedClients();
}

bool ControlServer::running() const {
  return core_->running();
}

int ControlServer::connected_client_count() const {
  return core_->connected_client_count();
}

Revision ControlServer::revision() const {
  return core_->revision();
}

base::FilePath ControlServer::socket_path() const {
  return core_->socket_path();
}

}  // namespace ahoi::control

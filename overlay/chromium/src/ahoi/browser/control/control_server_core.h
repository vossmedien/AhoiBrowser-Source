// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_SERVER_CORE_H_
#define AHOI_BROWSER_CONTROL_CONTROL_SERVER_CORE_H_

// Internal to control_server*.cc: the server's state and its dispatch. It is a
// header only so the batch runner and the client list can live in their own
// translation units under the line budget; nothing outside ControlServer may
// include it.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/control/control_batch.h"
#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/handlers/event_bridge.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/task/sequenced_task_runner.h"

class PrefService;

namespace ahoi::control {

class ControlServer::Core {
 public:
  Core(PrefService* prefs,
       base::FilePath profile_path,
       std::string product_version,
       std::string chromium_version);
  ~Core();

  void SetMethods(std::vector<MethodSpec> methods);
  ControlResult SubscribeEvents(int64_t connection_id,
                                BrowserWindowInterface* browser,
                                SessionBridge* session_bridge,
                                std::vector<std::string> names,
                                EventSubscriptionOptions options);
  ControlResult UnsubscribeEvents(int64_t connection_id,
                                  std::vector<std::string> names);
  bool Start();
  void StartInBackground();
  void Stop();
  void DisconnectAllClients();
  void DisconnectClient(int64_t connection_id);
  std::vector<ConnectedClient> ConnectedClients() const;
  bool running() const;
  int connected_client_count() const;
  Revision revision() const;
  const base::FilePath& socket_path() const;

 private:
  struct ConnectionState {
    bool authenticated = false;
    std::string client;
    std::string token_id;
    ScopeSet scopes;
    IdempotencyCache idempotency;
    // Mutations still running, by request_id, with the JSON-RPC ids of the
    // retries that wait for them. Each gets the first call's answer.
    std::map<std::string, std::vector<std::optional<int>>, std::less<>>
        running;
  };

  // Receives the answer of one batch step instead of the socket.
  using StepSink = base::OnceCallback<void(Response)>;

  // Everything a deferred call needs once its answer arrives: the client may
  // have disconnected in the meantime, so nothing is dereferenced early.
  struct DeferredCall {
    DeferredCall();
    DeferredCall(DeferredCall&&);
    DeferredCall& operator=(DeferredCall&&);
    ~DeferredCall();

    int64_t connection_id = 0;
    std::string client;
    std::string method;
    std::vector<std::string> param_names;
    std::optional<int> request_id;
    std::optional<std::string> idempotency_key;
    bool mutates_state = false;
    // Set for a batch step: the answer goes to the batch, not to the wire.
    StepSink sink;
  };

  // One running `batch` call. Steps run strictly one after the other; each one
  // goes through Dispatch(), so it gets its own scope check and audit line.
  struct BatchRun {
    BatchRun();
    BatchRun(BatchRun&&);
    BatchRun& operator=(BatchRun&&);
    ~BatchRun();

    int64_t connection_id = 0;
    std::string client;
    std::optional<int> id;
    std::vector<std::string> param_names;
    std::vector<BatchStep> steps;
    BatchOutcome outcome;
    bool stop_on_error = true;
    bool close_after = false;
    size_t next = 0;
  };

  void OnLine(int64_t connection_id, std::string line);
  void OnConnectionClosed(int64_t connection_id);
  Response Dispatch(int64_t connection_id,
                    ConnectionState& connection,
                    const Request& request,
                    bool* close_after,
                    bool* deferred,
                    StepSink sink = StepSink());
  void CompleteDeferred(DeferredCall call, ControlResult result);
  void DeliverEvent(int64_t connection_id, const Notification& notification);
  Response HandleHello(ConnectionState& connection,
                       const Request& request,
                       bool* close_after);
  void OnSocketCreated(ControlListenSocket listening);
  void ListenOn(ControlListenSocket listening);
  void RecordAudit(const ConnectionState& connection,
                   const RequestParseResult& parsed,
                   const Response& response);
  Revision NextRevision();

  // control_server_batch.cc
  Response StartBatch(int64_t connection_id,
                      const Request& request,
                      bool* deferred);
  void RunNextBatchStep(int64_t batch_key);
  void OnBatchStepDone(int64_t batch_key, Response response);
  void FinishBatch(int64_t batch_key);

  raw_ptr<PrefService> const prefs_;
  const base::FilePath profile_path_;
  const base::FilePath socket_path_;
  const std::string product_version_;
  const std::string chromium_version_;
  const scoped_refptr<base::SequencedTaskRunner> ui_runner_;
  const std::unique_ptr<ControlAuditLog> audit_;
  scoped_refptr<ControlSocketLayer> layer_;
  scoped_refptr<base::SequencedTaskRunner> socket_runner_;
  std::map<std::string, MethodSpec, std::less<>> methods_;
  std::map<int64_t, ConnectionState> connections_;
  // One event bridge per profile, started on the first subscribe. Handles are
  // grouped by connection so a closed connection drops its subscriptions.
  std::unique_ptr<EventBridge> events_;
  std::map<int64_t, EventBridge::SubscriptionId> subscription_by_connection_;
  std::map<int64_t, BatchRun> batches_;
  int64_t next_batch_key_ = 0;
  Revision revision_ = kInitialRevision;

  SEQUENCE_CHECKER(sequence_checker_);
  // A background start is running; a second one would race for the path.
  bool creating_socket_ = false;
  // Whether that start is still wanted; Stop withdraws it.
  bool socket_wanted_ = false;
  base::WeakPtrFactory<Core> weak_factory_{this};
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_SERVER_CORE_H_

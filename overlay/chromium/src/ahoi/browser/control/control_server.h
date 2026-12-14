// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_SERVER_H_
#define AHOI_BROWSER_CONTROL_CONTROL_SERVER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/values.h"

class BrowserWindowInterface;
class PrefService;

namespace ahoi {
class SessionBridge;
}  // namespace ahoi

namespace ahoi::control {

// Identity of the calling connection, handed to every method handler. It is
// valid only for the duration of the call; handlers must not retain it.
// `read_private` is a modifier: handlers check it to decide whether private
// windows are included, it never grants access on its own.
struct ClientContext {
  std::string client;
  std::string token_id;
  ScopeSet scopes;
  // The calling connection, so an event subscription can be bound to it and
  // dropped with it (AC-30).
  int64_t connection_id = 0;
};

// One dispatchable method. The server checks `required_scope` before the
// handler runs. `mutates_state` makes the server stamp the profile revision on
// success and enables the per-connection request_id replay cache. Handlers use
// the shared ControlResult, so WP-02+ can register free functions directly.
// A tool that reads without an argument and writes with it names that argument
// in `mutating_param`: only a call carrying it counts as a mutation, the read
// form keeps the revision and reports it unchanged.
// Completes one deferred call. The server stamps the revision, fills the
// idempotency cache, writes the audit record and sends the response; a handler
// therefore never touches the wire format itself.
using DeferredCompletion = base::OnceCallback<void(ControlResult)>;

// A handler that answers later on the UI sequence. Product services such as
// HistoryService and DevTools only answer asynchronously, and Chromium forbids
// blocking the UI thread, so those tools must not wait inline.
using DeferredHandler = base::RepeatingCallback<void(
    const ClientContext&, const base::DictValue&, DeferredCompletion)>;

// One authenticated connection as the sidebar indicator shows it.
struct ConnectedClient {
  int64_t connection_id = 0;
  // The name the client gave in `session.hello`, cleaned for display.
  std::string name;
};

struct MethodSpec {
  std::string method;
  std::optional<Scope> required_scope;
  bool mutates_state = false;
  std::string mutating_param;
  base::RepeatingCallback<ControlResult(const ClientContext&,
                                        const base::DictValue&)>
      handler;
  // When set, `handler` is unused and the response is sent from `completion`.
  DeferredHandler deferred_handler;
};

// ACP/1 endpoint of one profile: a UNIX socket at `<profil>/control.sock`,
// mode 0600, in a 0700 directory. The object lives on the UI thread; all method
// handlers run there synchronously. Socket I/O (accept, read, write) runs on a
// dedicated SequencedTaskRunner and marshals every frame to the UI thread.
//
// The server never opens a TCP listener and only accepts connections from the
// same UID. It starts only while `ahoi.control.enabled` is true; the owner is
// responsible for calling Stop() when the pref turns off.
class ControlServer {
 public:
  ControlServer(PrefService* prefs,
                base::FilePath profile_path,
                std::string product_version,
                std::string chromium_version);
  ~ControlServer();

  ControlServer(const ControlServer&) = delete;
  ControlServer& operator=(const ControlServer&) = delete;

  // Registers the dispatch table. `session.hello` is built in and cannot be
  // replaced. Call before Start(); later calls apply to the next Start().
  void SetMethods(std::vector<MethodSpec> methods);

  // Creates the socket and starts accepting. Returns false when control is
  // disabled, the profile path is unusable or the socket cannot be bound. The
  // call is idempotent while running. It blocks on the file system, which the
  // UI thread allows only during startup.
  bool Start();
  // The same for a browser that is running: the socket is created off the UI
  // thread and running() turns true once it listens.
  void StartInBackground();
  // Closes every connection, removes the socket and stops the I/O sequence.
  void Stop();

  // Closes all open connections immediately and drops their copied scopes,
  // while keeping the listener. Token revocation and rotation must call this;
  // independently, the server revalidates the token on every call, so a removed
  // token closes its connections even if the caller forgets.
  void DisconnectAllClients();
  // Closes one connection and drops its subscription and running batch. An
  // unknown id is ignored.
  void DisconnectClient(int64_t connection_id);
  // Authenticated connections in connection order.
  std::vector<ConnectedClient> ConnectedClients() const;

  // `events.subscribe`: starts the event bridge for `browser` on demand and
  // registers one subscription bound to `connection_id`. The returned result is
  // the tool payload (`subscriptionId`, `subscribed`).
  ControlResult SubscribeEvents(int64_t connection_id,
                                BrowserWindowInterface* browser,
                                SessionBridge* session_bridge,
                                std::vector<std::string> names,
                                EventSubscriptionOptions options = {});

  // `events.unsubscribe`: drops the listed names, or the whole subscription for
  // an empty list. An unknown handle is `not_found`.
  ControlResult UnsubscribeEvents(int64_t connection_id,
                                  std::vector<std::string> names);

  // True while the socket exists.
  bool running() const;
  // Authenticated connections, i.e. clients that completed `session.hello`.
  int connected_client_count() const;
  Revision revision() const;
  base::FilePath socket_path() const;

 private:
  class Core;

  std::unique_ptr<Core> core_;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_SERVER_H_

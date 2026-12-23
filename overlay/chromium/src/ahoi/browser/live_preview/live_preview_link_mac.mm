// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_link.h"

#import <Foundation/Foundation.h>
#import <Network/Network.h>
#import <Security/Security.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/apple/foundation_util.h"
#include "base/check.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

namespace ahoi::live_preview {
namespace {

constexpr std::string_view kKeyIdentity = "ahoi-tab-1";
constexpr uint32_t kMaxReceive = 512 * 1024;
constexpr uint32_t kListenLimit = 8;
// Connections that have not proven the key yet. A newcomer replaces the oldest,
// so silent ones cannot keep the user's own devices out.
constexpr size_t kMaxHandshakes = 8;
constexpr base::TimeDelta kHandshakeTimeout = base::Seconds(5);

dispatch_data_t ToDispatchData(base::span<const uint8_t> bytes) {
  return dispatch_data_create(bytes.data(), bytes.size(), nil,
                              DISPATCH_DATA_DESTRUCTOR_DEFAULT);
}

// TLS 1.2 with a pre-shared key: whoever lacks the key derived from the
// user's sync key fails the handshake on either side.
nw_parameters_t SecureParameters(const LinkKey& key) {
  dispatch_data_t secret = ToDispatchData(key);
  dispatch_data_t identity = ToDispatchData(base::as_byte_span(kKeyIdentity));
  nw_parameters_t parameters = nw_parameters_create_secure_tcp(
      ^(nw_protocol_options_t options) {
        sec_protocol_options_t tls = nw_tls_copy_sec_protocol_options(options);
        sec_protocol_options_set_min_tls_protocol_version(
            tls, tls_protocol_version_TLSv12);
        sec_protocol_options_set_max_tls_protocol_version(
            tls, tls_protocol_version_TLSv12);
        sec_protocol_options_add_pre_shared_key(tls, secret, identity);
        sec_protocol_options_append_tls_ciphersuite(
            tls,
            static_cast<tls_ciphersuite_t>(TLS_PSK_WITH_AES_128_GCM_SHA256));
      },
      ^(nw_protocol_options_t options) {
        nw_tcp_options_set_no_delay(options, true);
        nw_tcp_options_set_enable_keepalive(options, true);
        nw_tcp_options_set_keepalive_idle_time(options, 5);
        nw_tcp_options_set_keepalive_interval(options, 5);
        nw_tcp_options_set_keepalive_count(options, 3);
      });
  nw_parameters_set_include_peer_to_peer(parameters, false);
  return parameters;
}

class LinkMac final : public Link {
 public:
  LinkMac(nw_connection_t connection, MessageReader::Accepts accepts)
      : connection_(connection), reader_(accepts) {}
  LinkMac(const LinkMac&) = delete;
  LinkMac& operator=(const LinkMac&) = delete;
  ~LinkMac() override { nw_connection_cancel(connection_); }

  // Runs the handshake before Start(). `on_done` learns whether the other side
  // has the key and may destroy the link.
  void Handshake(base::OnceCallback<void(bool)> on_done) {
    on_handshake_ = std::move(on_done);
    timeout_.Start(FROM_HERE, kHandshakeTimeout,
                   base::BindOnce(&LinkMac::Close, base::Unretained(this)));
    Connect();
  }

  void Start(MessageCallback on_message, base::OnceClosure on_closed) override {
    CHECK(!on_message_);
    on_message_ = std::move(on_message);
    on_closed_ = std::move(on_closed);
    if (!connecting_) {
      Connect();
    }
    Receive();
  }

  void Send(std::vector<uint8_t> message) override {
    base::WeakPtr<LinkMac> weak = weak_factory_.GetWeakPtr();
    nw_connection_send(connection_, ToDispatchData(message),
                       NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT, true,
                       ^(nw_error_t error) {
                         if (error && weak) {
                           weak->Close();
                         }
                       });
  }

 private:
  void Connect() {
    connecting_ = true;
    base::WeakPtr<LinkMac> weak = weak_factory_.GetWeakPtr();
    nw_connection_set_queue(connection_, dispatch_get_main_queue());
    nw_connection_set_state_changed_handler(
        connection_, ^(nw_connection_state_t state, nw_error_t error) {
          if (!weak) {
            return;
          }
          if (state == nw_connection_state_failed ||
              state == nw_connection_state_cancelled) {
            weak->Close();
          } else if (state == nw_connection_state_ready) {
            weak->OnReady();
          }
        });
    nw_connection_start(connection_);
  }

  void OnReady() {
    timeout_.Stop();
    if (on_handshake_) {
      std::move(on_handshake_).Run(true);
    }
  }

  void Receive() {
    base::WeakPtr<LinkMac> weak = weak_factory_.GetWeakPtr();
    nw_connection_receive(
        connection_, 1, kMaxReceive,
        ^(dispatch_data_t content, nw_content_context_t context, bool complete,
          nw_error_t error) {
          if (weak) {
            weak->OnReceived(content, error || (complete && !content));
          }
        });
  }

  void OnReceived(dispatch_data_t content, bool ended) {
    __block bool intact = true;
    if (content) {
      MessageReader* reader = &reader_;
      dispatch_data_apply(content, ^bool(dispatch_data_t region, size_t offset,
                                         const void* bytes, size_t size) {
        // SAFETY: dispatch_data_apply() hands out `size` readable bytes.
        intact = reader->Append(UNSAFE_BUFFERS(
            base::span(static_cast<const uint8_t*>(bytes), size)));
        return intact;
      });
    }
    base::WeakPtr<LinkMac> weak = weak_factory_.GetWeakPtr();
    while (std::optional<Message> message = reader_.Next()) {
      on_message_.Run(std::move(*message));
      if (!weak) {
        return;
      }
    }
    if (ended || !intact) {
      Close();
      return;
    }
    Receive();
  }

  void Close() {
    timeout_.Stop();
    nw_connection_cancel(connection_);
    if (on_handshake_) {
      std::move(on_handshake_).Run(false);
    } else if (on_closed_) {
      std::move(on_closed_).Run();
    }
  }

  nw_connection_t __strong connection_;
  MessageReader reader_;
  bool connecting_ = false;
  base::OneShotTimer timeout_;
  base::OnceCallback<void(bool)> on_handshake_;
  MessageCallback on_message_;
  base::OnceClosure on_closed_;
  base::WeakPtrFactory<LinkMac> weak_factory_{this};
};

class LinkListenerMac final : public LinkListener {
 public:
  LinkListenerMac(const LinkKey& key,
                  const std::string& service_name,
                  NewLinkCallback on_link)
      : listener_(nw_listener_create(SecureParameters(key))),
        on_link_(std::move(on_link)) {
    if (!listener_) {
      return;
    }
    nw_listener_set_queue(listener_, dispatch_get_main_queue());
    nw_listener_set_new_connection_limit(listener_, kListenLimit);
    nw_listener_set_advertise_descriptor(
        listener_, nw_advertise_descriptor_create_bonjour_service(
                       service_name.c_str(), kServiceType, nil));
    base::WeakPtr<LinkListenerMac> weak = weak_factory_.GetWeakPtr();
    nw_listener_set_new_connection_handler(
        listener_, ^(nw_connection_t connection) {
          if (!weak) {
            nw_connection_cancel(connection);
            return;
          }
          // The limit counts down with every connection.
          nw_listener_set_new_connection_limit(weak->listener_, kListenLimit);
          weak->OnConnection(connection);
        });
    nw_listener_start(listener_);
  }
  LinkListenerMac(const LinkListenerMac&) = delete;
  LinkListenerMac& operator=(const LinkListenerMac&) = delete;
  ~LinkListenerMac() override {
    if (listener_) {
      nw_listener_cancel(listener_);
    }
  }

 private:
  void OnConnection(nw_connection_t connection) {
    if (handshakes_.size() >= kMaxHandshakes) {
      handshakes_.erase(handshakes_.begin());
    }
    handshakes_.push_back(std::make_unique<LinkMac>(
        connection, MessageReader::Accepts::kControlOnly));
    LinkMac* const link = handshakes_.back().get();
    link->Handshake(base::BindOnce(&LinkListenerMac::OnHandshake,
                                   weak_factory_.GetWeakPtr(), link));
  }

  void OnHandshake(LinkMac* link, bool trusted) {
    const auto found =
        std::ranges::find(handshakes_, link, &std::unique_ptr<LinkMac>::get);
    CHECK(found != handshakes_.end());
    std::unique_ptr<LinkMac> owned = std::move(*found);
    handshakes_.erase(found);
    if (trusted) {
      on_link_.Run(std::move(owned));
    }
  }

  nw_listener_t __strong listener_;
  std::vector<std::unique_ptr<LinkMac>> handshakes_;
  NewLinkCallback on_link_;
  base::WeakPtrFactory<LinkListenerMac> weak_factory_{this};
};

class LinkSearchMac final : public LinkSearch {
 public:
  LinkSearchMac(const LinkKey& key,
                base::RepeatingCallback<bool(std::string_view)> matches,
                base::OnceCallback<void(std::unique_ptr<Link>)> on_found)
      : key_(key),
        matches_(std::move(matches)),
        on_found_(std::move(on_found)),
        browser_(nw_browser_create(
            nw_browse_descriptor_create_bonjour_service(kServiceType, nil),
            nw_parameters_create())) {
    base::WeakPtr<LinkSearchMac> weak = weak_factory_.GetWeakPtr();
    nw_browser_set_queue(browser_, dispatch_get_main_queue());
    nw_browser_set_browse_results_changed_handler(
        browser_, ^(nw_browse_result_t old_result,
                    nw_browse_result_t new_result, bool batch_complete) {
          if (weak && new_result) {
            weak->OnResult(new_result);
          }
        });
    nw_browser_start(browser_);
  }
  LinkSearchMac(const LinkSearchMac&) = delete;
  LinkSearchMac& operator=(const LinkSearchMac&) = delete;
  ~LinkSearchMac() override { nw_browser_cancel(browser_); }

 private:
  void OnResult(nw_browse_result_t result) {
    nw_endpoint_t endpoint = nw_browse_result_copy_endpoint(result);
    const char* name = nw_endpoint_get_bonjour_service_name(endpoint);
    if (!on_found_ || !name || !matches_.Run(name)) {
      return;
    }
    std::move(on_found_).Run(std::make_unique<LinkMac>(
        nw_connection_create(endpoint, SecureParameters(key_)),
        MessageReader::Accepts::kEverything));
  }

  const LinkKey key_;
  base::RepeatingCallback<bool(std::string_view)> matches_;
  base::OnceCallback<void(std::unique_ptr<Link>)> on_found_;
  nw_browser_t __strong browser_;
  base::WeakPtrFactory<LinkSearchMac> weak_factory_{this};
};

}  // namespace

std::unique_ptr<LinkListener> ListenForLinks(const LinkKey& key,
                                             std::string service_name,
                                             NewLinkCallback on_link) {
  return std::make_unique<LinkListenerMac>(key, service_name,
                                           std::move(on_link));
}

std::unique_ptr<LinkSearch> SearchForLink(
    const LinkKey& key,
    base::RepeatingCallback<bool(std::string_view)> matches,
    base::OnceCallback<void(std::unique_ptr<Link>)> on_found) {
  return std::make_unique<LinkSearchMac>(key, std::move(matches),
                                         std::move(on_found));
}

}  // namespace ahoi::live_preview

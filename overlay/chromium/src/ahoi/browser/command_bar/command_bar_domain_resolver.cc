// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_domain_resolver.h"

#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_domain_guess.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/address_list.h"
#include "net/base/host_port_pair.h"
#include "net/base/net_errors.h"
#include "net/base/network_anonymization_key.h"
#include "net/base/request_priority.h"
#include "net/dns/public/host_resolver_results.h"
#include "net/dns/public/resolve_error_info.h"
#include "services/network/public/cpp/simple_host_resolver.h"
#include "services/network/public/mojom/host_resolver.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace ahoi {

namespace {

// Resolves through the profile's own network context, so the user's DNS
// settings (system resolver or secure DNS) apply exactly as for navigation.
// Only the host is resolved: no connection is opened and no HTTP request is
// sent. A transient network anonymization key keeps the lookup out of every
// site's DNS cache partition.
class NetworkContextDomainResolver final : public CommandBarDomainResolver {
 public:
  explicit NetworkContextDomainResolver(
      content::StoragePartition* storage_partition)
      : storage_partition_(storage_partition) {
    CancelAll();
  }

  void Resolve(const std::string& host, ResolvedCallback callback) override {
    auto parameters = network::mojom::ResolveHostParameters::New();
    parameters->initial_priority = net::RequestPriority::IDLE;
    resolver_->ResolveHost(
        network::mojom::HostResolverHost::NewHostPortPair(
            net::HostPortPair(host, 443)),
        net::NetworkAnonymizationKey::CreateTransient(), std::move(parameters),
        base::BindOnce(
            [](ResolvedCallback callback, int result,
               const net::ResolveErrorInfo&,
               const net::AddressList& addresses,
               const net::HostResolverEndpointResults&) {
              std::move(callback).Run(result == net::OK && !addresses.empty());
            },
            std::move(callback)));
  }

  // Destroying the SimpleHostResolver cancels its pending lookups.
  void CancelAll() override {
    resolver_ = network::SimpleHostResolver::Create(base::BindRepeating(
        [](content::StoragePartition* partition)
            -> network::mojom::NetworkContext* {
          return partition->GetNetworkContext();
        },
        storage_partition_.get()));
  }

 private:
  raw_ptr<content::StoragePartition> storage_partition_;
  std::unique_ptr<network::SimpleHostResolver> resolver_;
};

}  // namespace

std::unique_ptr<CommandBarDomainResolver> CreateCommandBarDomainResolver(
    content::StoragePartition* storage_partition) {
  CHECK(storage_partition);
  return std::make_unique<NetworkContextDomainResolver>(storage_partition);
}

}  // namespace ahoi

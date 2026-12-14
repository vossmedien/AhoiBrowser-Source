// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_RESOLVER_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_RESOLVER_H_

#include <memory>

namespace content {
class StoragePartition;
}

namespace ahoi {

class CommandBarDomainResolver;

// DNS-only resolver on `storage_partition`'s network context, which must
// outlive the resolver (the profile's default partition does).
std::unique_ptr<CommandBarDomainResolver> CreateCommandBarDomainResolver(
    content::StoragePartition* storage_partition);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_RESOLVER_H_

// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_extension_inventory.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/importer/arc/arc_import_discovery.h"
#include "ahoi/browser/importer/arc/arc_import_safe_files.h"
#include "base/base64.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/scoped_file.h"
#include "base/json/json_reader.h"
#include "base/posix/eintr_wrapper.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "base/version.h"
#include "components/crx_file/id_util.h"
#include "components/version_info/version_info.h"
#include "crypto/hash.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"

namespace ahoi::importer::arc {
namespace {

constexpr int64_t kMaxPreferencesBytes = 2 * 1024 * 1024;
constexpr int64_t kMaxManifestBytes = 256 * 1024;
constexpr size_t kMaxExtensionRecords = 1024;
constexpr size_t kMaxExtensions = 256;
constexpr size_t kMaxTextBytes = 512;

struct MetadataFile {
  base::FilePath path;
  safe_files::BackupFileState state;
};

// Pin every directory by descriptor, including ancestors. Checking IsLink
// before a pathname-based open would still follow a raced parent symlink.
base::File OpenMetadata(const base::FilePath& path) {
  if (!path.IsAbsolute() || path.ReferencesParent()) {
    return base::File(base::File::FILE_ERROR_SECURITY);
  }
  const auto components = path.GetComponents();
  base::ScopedFD directory(HANDLE_EINTR(open(
      "/", O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW)));
  if (!directory.is_valid() || components.size() < 2) {
    return base::File(base::File::FILE_ERROR_SECURITY);
  }
  for (size_t i = 1; i + 1 < components.size(); ++i) {
    base::ScopedFD next(HANDLE_EINTR(openat(
        directory.get(), components[i].c_str(),
        O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW | O_NONBLOCK)));
    if (!next.is_valid()) {
      return base::File(base::File::FILE_ERROR_SECURITY);
    }
    directory = std::move(next);
  }
  base::ScopedFD descriptor(HANDLE_EINTR(openat(
      directory.get(), components.back().c_str(),
      O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)));
  struct stat state;
  if (!descriptor.is_valid() || fstat(descriptor.get(), &state) != 0 ||
      !S_ISREG(state.st_mode) || state.st_nlink != 1 ||
      state.st_uid != getuid()) {
    return base::File(base::File::FILE_ERROR_SECURITY);
  }
  return base::File(std::move(descriptor));
}

std::optional<base::DictValue> ReadMetadata(
    const base::FilePath& path,
    int64_t limit,
    std::vector<MetadataFile>* files) {
  auto file = OpenMetadata(path);
  const int64_t size = file.IsValid() ? file.GetLength() : -1;
  base::File::Info before;
  base::File::Info after;
  if (size < 0 || size > limit || !file.GetInfo(&before) ||
      before.size != size) {
    return std::nullopt;
  }
  std::string json(static_cast<size_t>(size), '\0');
  if (!file.ReadAndCheck(0, base::as_writable_byte_span(json)) ||
      !file.GetInfo(&after) || before.size != after.size ||
      before.last_modified != after.last_modified ||
      before.creation_time != after.creation_time) {
    return std::nullopt;
  }
  auto result = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC, 64);
  if (result) {
    files->push_back({path,
                      {.present = true,
                       .sha256 = base::HexEncodeLower(crypto::hash::Sha256(json)),
                       .size = size,
                       .modified_unix_ms =
                           after.last_modified.InMillisecondsSinceUnixEpoch(),
                       .created_unix_ms =
                           after.creation_time.InMillisecondsSinceUnixEpoch()}});
  }
  return result;
}

bool ValidText(const std::string* value) {
  return value && !value->empty() && value->size() <= kMaxTextBytes &&
         base::IsStringUTF8(*value) &&
         std::ranges::none_of(*value, [](unsigned char c) {
           return c < 0x20 || c == 0x7f;
         });
}

bool ValidProfileName(const std::string& name) {
  return name == "Default" ||
         (name.starts_with("Profile ") && name.size() > 8 &&
          std::ranges::all_of(name.substr(8), base::IsAsciiDigit<char>));
}

std::optional<base::FilePath> InstalledManifestPath(
    const ArcBrowserProfile& profile,
    const std::string& id,
    const std::string& version,
    const std::string* stored_path) {
  if (!stored_path || stored_path->size() > kMaxTextBytes) {
    return std::nullopt;
  }
  const base::FilePath relative(*stored_path);
  const auto components = relative.GetComponents();
  if (relative.IsAbsolute() || relative.ReferencesParent() ||
      components.size() != 2 || components[0] != id ||
      !components[1].starts_with(version + "_")) {
    return std::nullopt;
  }
  const std::string suffix = components[1].substr(version.size() + 1);
  if (suffix.empty() ||
      !std::ranges::all_of(suffix, base::IsAsciiDigit<char>)) {
    return std::nullopt;
  }
  return profile.path.AppendASCII("Extensions")
      .Append(relative)
      .AppendASCII("manifest.json");
}

void Classify(const base::DictValue& record,
              const base::DictValue& manifest,
              ArcExtensionEntry* entry) {
  using namespace ahoi::extensions;
  if (entry->id == kUboFormerClassicWebStoreExtensionId) {
    entry->name = "uBlock Origin Classic (Chrome Web Store)";
    entry->unavailable_reason = "formerClassic";
    return;
  }
  if (entry->id == kUboLiteExtensionId) {
    // Ahoi anchors the pinned Official GitHub Classic release (ADR 0004). Lite
    // is never an install target of a takeover: the wish is mapped onto the
    // Classic wish, so the Arc section opens the verified Classic dialog
    // instead of starting a Web Store download of Lite. That store download was
    // the path that ended in "Image decode failed" and left profiles with Lite
    // instead of Classic.
    entry->name = "uBlock Origin (Classic statt Lite)";
    entry->route = ArcExtensionRoute::kPinnedClassic;
    return;
  }
  if (entry->id == kUboClassicExtensionId) {
    entry->name = "uBlock Origin Classic (Official GitHub release)";
  }
  const auto* key = manifest.FindString("key");
  std::string decoded_key;
  if (!key || key->size() > 8192 ||
      !base::Base64Decode(*key, &decoded_key) || decoded_key.empty() ||
      crx_file::id_util::GenerateId(decoded_key) != entry->id ||
      manifest.FindString("version") == nullptr ||
      *manifest.FindString("version") != entry->version ||
      manifest.contains("theme") || manifest.contains("app")) {
    entry->unavailable_reason = "identity";
    return;
  }
  if (entry->id == kUboClassicExtensionId) {
    if (manifest.FindInt("manifest_version") == 2 &&
        entry->version == kUboClassicVersion &&
        base::HexEncodeLower(crypto::hash::Sha256(decoded_key)) ==
            kUboClassicCrxPublicKeySha256 &&
        IsUboClassicEnabled()) {
      entry->route = ArcExtensionRoute::kPinnedClassic;
    } else {
      entry->unavailable_reason = "identity";
    }
    return;
  }
  if (manifest.FindInt("manifest_version") != 3) {
    entry->unavailable_reason = "manifestV2";
    return;
  }
  const auto* minimum = manifest.FindString("minimum_chrome_version");
  if (minimum && (!base::Version(*minimum).IsValid() ||
                  version_info::GetVersion().CompareTo(base::Version(*minimum)) <
                      0)) {
    entry->unavailable_reason = "incompatible";
    return;
  }
  if (record.FindBool("from_webstore") != true ||
      !manifest.FindString("update_url") ||
      *manifest.FindString("update_url") !=
          "https://clients2.google.com/service/update2/crx") {
    entry->unavailable_reason = "source";
    return;
  }
  entry->route = ArcExtensionRoute::kWebStore;
}

}  // namespace

ArcExtensionInventory ReadArcExtensionInventory(
    const ArcSource& source,
    const std::vector<std::string>& selected_profiles) {
  const ArcExtensionInventory invalid{
      .status = ArcExtensionInventoryStatus::kInvalidMetadata};
  if (selected_profiles.empty() ||
      selected_profiles.size() > kMaxBrowserProfileCount ||
      !source.arc_root.IsAbsolute() || source.arc_root.ReferencesParent()) {
    return invalid;
  }
  std::map<std::string, ArcExtensionEntry> entries;
  std::vector<MetadataFile> files;
  std::vector<base::FilePath> absent_files;
  size_t record_count = 0;
  std::vector<std::string> visited_profiles;
  for (const auto& name : selected_profiles) {
    const auto profile = std::ranges::find(source.browser_profiles, name,
                                           &ArcBrowserProfile::directory_name);
    if (!ValidProfileName(name) || std::ranges::contains(visited_profiles, name) ||
        profile == source.browser_profiles.end() ||
        profile->path != source.arc_root.AppendASCII("User Data").AppendASCII(name)) {
      return invalid;
    }
    visited_profiles.push_back(name);
    base::DictValue records;
    for (const char* filename : {"Preferences", "Secure Preferences"}) {
      const auto path = profile->path.AppendASCII(filename);
      if (filename == std::string_view("Secure Preferences") &&
          safe_files::IsPathMissingNoFollow(path)) {
        absent_files.push_back(path);
        continue;
      }
      auto preferences = ReadMetadata(path, kMaxPreferencesBytes, &files);
      if (!preferences) {
        return invalid;
      }
      const auto* registered =
          preferences->FindDictByDottedPath("extensions.settings");
      if (!registered) {
        continue;
      }
      record_count += registered->size();
      if (record_count > kMaxExtensionRecords) {
        return invalid;
      }
      for (const auto [id, record] : *registered) {
        const auto* previous = records.Find(id);
        if (previous && *previous != record) {
          return invalid;
        }
        records.Set(id, record.Clone());
      }
    }
    for (const auto [id, value] : records) {
      const auto* record = value.GetIfDict();
      if (!crx_file::id_util::IdIsValid(id) || !record ||
          record->FindInt("location") != static_cast<int>(
              ::extensions::mojom::ManifestLocation::kInternal)) {
        continue;
      }
      const auto* saved_manifest = record->FindDict("manifest");
      if (!saved_manifest || !ValidText(saved_manifest->FindString("name")) ||
          !ValidText(saved_manifest->FindString("version")) ||
          !base::Version(*saved_manifest->FindString("version")).IsValid()) {
        continue;  // Stale tombstones are not installed extensions.
      }
      ArcExtensionEntry entry{
          .id = id,
          .name = *saved_manifest->FindString("name"),
          .version = *saved_manifest->FindString("version"),
          .profiles = {name},
      };
      const auto path = InstalledManifestPath(
          *profile, id, entry.version, record->FindString("path"));
      if (!path) {
        entry.unavailable_reason = "source";
      } else if (safe_files::IsPathMissingNoFollow(*path)) {
        entry.unavailable_reason = "unavailable";
        absent_files.push_back(*path);
      } else {
        auto manifest = ReadMetadata(*path, kMaxManifestBytes, &files);
        if (!manifest) {
          return invalid;
        }
        Classify(*record, *manifest, &entry);
      }
      auto [existing, inserted] = entries.try_emplace(id, entry);
      if (!inserted) {
        if (!std::ranges::contains(existing->second.profiles, name)) {
          existing->second.profiles.push_back(name);
        }
        if (existing->second.route != entry.route ||
            existing->second.unavailable_reason != entry.unavailable_reason) {
          existing->second.route = ArcExtensionRoute::kUnsupported;
          existing->second.unavailable_reason = "source";
        }
      }
      if (entries.size() > kMaxExtensions) {
        return invalid;
      }
    }
  }
  std::string fingerprint;
  for (const auto& metadata : files) {
    std::vector<MetadataFile> current;
    if (!ReadMetadata(metadata.path, metadata.state.size, &current) ||
        current.size() != 1 ||
        !safe_files::BackupFileStatesMatch(metadata.state, current[0].state)) {
      return invalid;
    }
    fingerprint.append(metadata.path.value()).append("\n");
    fingerprint.append(metadata.state.sha256).append("\n");
  }
  for (const auto& path : absent_files) {
    if (!safe_files::IsPathMissingNoFollow(path)) {
      return invalid;
    }
    fingerprint.append(path.value()).append("\nabsent\n");
  }
  ArcExtensionInventory result{
      .status = ArcExtensionInventoryStatus::kOk,
      .source_root = source.arc_root,
      .fingerprint = base::HexEncodeLower(crypto::hash::Sha256(fingerprint)),
  };
  for (auto& [id, entry] : entries) {
    result.entries.push_back(std::move(entry));
  }
  return result;
}

ArcExtensionInventory DiscoverArcExtensionInventory(
    const std::vector<std::string>& selected_profiles) {
  if (IsArcApplicationRunning()) {
    return {.status = ArcExtensionInventoryStatus::kSourceInUse};
  }
  auto discovery = DiscoverDefaultArcSource();
  if (discovery.status != ArcImportStatus::kOk || !discovery.source) {
    return {.status = ArcExtensionInventoryStatus::kUnavailable};
  }
  if (AreArcProfileFilesOpen(*discovery.source)) {
    return {.status = ArcExtensionInventoryStatus::kSourceInUse};
  }
  auto inventory = ReadArcExtensionInventory(*discovery.source, selected_profiles);
  if (IsArcApplicationRunning() || AreArcProfileFilesOpen(*discovery.source)) {
    return {.status = ArcExtensionInventoryStatus::kSourceInUse};
  }
  return inventory;
}

ArcExtensionTargetAction DecideArcExtensionTargetAction(
    const ArcExtensionEntry& entry,
    const std::vector<std::string>& installed_ids) {
  // Judge a mapped takeover by the identity the product would install, not by
  // the identity the source profile happens to carry.
  const std::string target_identity =
      entry.id == ahoi::extensions::kUboLiteExtensionId
          ? ahoi::extensions::kUboClassicExtensionId
          : entry.id;
  if (std::ranges::contains(installed_ids, target_identity)) {
    return ArcExtensionTargetAction::kAlreadyInstalled;
  }
  switch (entry.route) {
    case ArcExtensionRoute::kPinnedClassic:
      return ArcExtensionTargetAction::kShowClassicDialog;
    case ArcExtensionRoute::kWebStore:
      return ArcExtensionTargetAction::kStoreInstall;
    case ArcExtensionRoute::kUnsupported:
      return ArcExtensionTargetAction::kUnsupported;
  }
  return ArcExtensionTargetAction::kUnsupported;
}

bool ArcExtensionIsAlreadyInstalled(
    const ArcExtensionEntry& entry,
    const std::vector<std::string>& installed_ids) {
  return DecideArcExtensionTargetAction(entry, installed_ids) ==
         ArcExtensionTargetAction::kAlreadyInstalled;
}

}  // namespace ahoi::importer::arc

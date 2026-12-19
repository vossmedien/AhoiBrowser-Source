// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <set>
#include <string>
#include <utility>

#include "ahoi/browser/sync/browser_setting_catalog.h"
#include "ahoi/browser/sync/extension_setup_setting.h"
#include "ahoi/browser/sync/extension_storage_setting.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/test/source_root.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "crypto/sha2.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

class UnifiedSyncGoldenTest : public testing::Test {
 protected:
  void SetUp() override {
    const base::FilePath root = ahoi::test::SourceRoot();
    std::string bytes;
    ASSERT_TRUE(base::ReadFileToString(
        root.AppendASCII("ahoi/browser/sync/testdata/sync_wire_v3.json"),
        &bytes));
    ASSERT_EQ(
        "67f7d3f86aa7a2c7a0a786b36248c1de640fbbca632792bf4bddfc29ed16b22d",
        base::ToLowerASCII(base::HexEncode(crypto::SHA256HashString(bytes))));
    document_ = base::JSONReader::ReadDict(bytes, base::JSON_PARSE_RFC);
    ASSERT_TRUE(document_);
    ASSERT_EQ(3, document_->FindInt("model_version"));
    ASSERT_TRUE(document_->FindList("records"));
    ASSERT_EQ(35u, cases().size());
    for (const auto& value : cases()) {
      ASSERT_TRUE(value.is_dict());
      ASSERT_TRUE(value.GetDict().FindString("name"));
      ASSERT_TRUE(value.GetDict().FindString("payload"));
      ASSERT_TRUE(value.GetDict().FindInt("entity_type"));
    }
  }

  const base::ListValue& cases() const {
    return *document_->FindList("records");
  }

  bool Decodes(EntityType type, const base::DictValue& payload) {
    std::string bytes;
    EXPECT_TRUE(base::JSONWriter::Write(base::Value(payload.Clone()), &bytes));
    SyncRecord result;
    return DeserializeRecord(type, bytes, &result);
  }

  // The first golden case of `type`, or null (with a failure) when absent.
  const base::DictValue* Golden(EntityType type) {
    for (const auto& value : cases()) {
      const auto& item = value.GetDict();
      if (item.FindInt("entity_type") == static_cast<int>(type)) {
        return &item;
      }
    }
    ADD_FAILURE() << "no golden case for entity type "
                  << static_cast<int>(type);
    return nullptr;
  }

  base::DictValue Payload(const base::DictValue& golden) {
    auto payload = base::JSONReader::ReadDict(*golden.FindString("payload"),
                                              base::JSON_PARSE_RFC);
    EXPECT_TRUE(payload);
    return payload ? std::move(*payload) : base::DictValue();
  }

  std::optional<base::DictValue> document_;
};

TEST_F(UnifiedSyncGoldenTest, EveryEntityRoundTripsTheSameCanonicalBytes) {
  std::set<EntityType> seen;
  for (const auto& value : cases()) {
    const auto& item = value.GetDict();
    SCOPED_TRACE(*item.FindString("name"));
    const auto type = static_cast<EntityType>(*item.FindInt("entity_type"));
    const std::string& payload = *item.FindString("payload");
    SyncRecord decoded;
    ASSERT_TRUE(DeserializeRecord(type, payload, &decoded));
    EXPECT_EQ(type, GetEntityType(decoded));
    EXPECT_EQ(3, GetVersion(decoded).model_version);
    EXPECT_TRUE(HasCompleteFieldVersions(decoded));
    if (const auto* setting = std::get_if<PermittedSettingRecord>(&decoded);
        setting && IsExtensionSetupSettingId(setting->setting_id)) {
      const auto desired = DecodeExtensionSetupSetting(*setting);
      ASSERT_TRUE(desired);
      auto typed = EncodeExtensionSetupSetting(*desired, setting->version);
      ASSERT_TRUE(typed);
      EXPECT_TRUE(FitsBrowserSettingWireValue(typed->setting_id,
                                              typed->value_json));
      EXPECT_FALSE(FitsBrowserSettingWireValue(
          typed->setting_id,
          std::string(kMaxBrowserSettingWireValueBytes + 1, ' ')));
      EXPECT_FALSE(FitsBrowserSettingWireValue(typed->setting_id + ".unknown",
                                               typed->value_json));
      typed->field_versions = setting->field_versions;
      EXPECT_EQ(*setting, *typed);
    }
    if (const auto* setting = std::get_if<PermittedSettingRecord>(&decoded);
        setting && IsExtensionStorageSettingId(setting->setting_id)) {
      const auto desired = DecodeExtensionStorageSetting(*setting);
      ASSERT_TRUE(desired);
      auto typed = EncodeExtensionStorageSetting(*desired, setting->version);
      ASSERT_TRUE(typed);
      EXPECT_TRUE(FitsBrowserSettingWireValue(typed->setting_id,
                                              typed->value_json));
      typed->field_versions = setting->field_versions;
      EXPECT_EQ(*setting, *typed);
    }
    std::string encoded;
    ASSERT_TRUE(SerializeRecord(decoded, &encoded));
    EXPECT_EQ(payload, encoded);
    seen.insert(type);
  }
  EXPECT_EQ(15u, seen.size());
}

TEST_F(UnifiedSyncGoldenTest, OldAndUnknownFormatsAreRejectedForEveryEntity) {
  constexpr std::array<int, 4> kUnsupported = {0, 1, 2, 4};
  for (const auto& value : cases()) {
    const auto& item = value.GetDict();
    SCOPED_TRACE(*item.FindString("name"));
    const auto type = static_cast<EntityType>(*item.FindInt("entity_type"));
    for (int version : kUnsupported) {
      auto payload = base::JSONReader::ReadDict(*item.FindString("payload"),
                                                base::JSON_PARSE_RFC);
      ASSERT_TRUE(payload);
      payload->Set("model_version", version);
      payload->Set("version_model", version);
      EXPECT_FALSE(Decodes(type, *payload));
    }
  }
}

TEST_F(UnifiedSyncGoldenTest,
       IncomingMissingOrUnknownFieldsNeverGetSyntheticClocks) {
  for (const auto& value : cases()) {
    const auto& item = value.GetDict();
    SCOPED_TRACE(*item.FindString("name"));
    const auto type = static_cast<EntityType>(*item.FindInt("entity_type"));
    auto payload = base::JSONReader::ReadDict(*item.FindString("payload"),
                                              base::JSON_PARSE_RFC);
    ASSERT_TRUE(payload);
    auto* fields = payload->FindDict("field_versions");
    ASSERT_TRUE(fields);
    ASSERT_FALSE(fields->empty());
    const std::string first(fields->begin()->first);
    const auto clock = fields->begin()->second.Clone();
    fields->Remove(first);
    EXPECT_FALSE(Decodes(type, *payload));
    fields->Set("unknown_field", clock.Clone());
    EXPECT_FALSE(Decodes(type, *payload));
    payload->Remove("field_versions");
    EXPECT_FALSE(Decodes(type, *payload));
  }
}

TEST_F(UnifiedSyncGoldenTest,
       LogicalNumbersRejectBooleanFractionNegativeAndOverflow) {
  const std::array<base::Value, 4> invalid = {base::Value(true),
                                              base::Value(0.5), base::Value(-1),
                                              base::Value(4294967296.0)};
  for (const auto& value : cases()) {
    const auto& item = value.GetDict();
    SCOPED_TRACE(*item.FindString("name"));
    const auto type = static_cast<EntityType>(*item.FindInt("entity_type"));
    for (const auto& number : invalid) {
      auto payload = base::JSONReader::ReadDict(*item.FindString("payload"),
                                                base::JSON_PARSE_RFC);
      ASSERT_TRUE(payload);
      payload->Set("version_logical", number.Clone());
      EXPECT_FALSE(Decodes(type, *payload));
    }
  }
}

TEST_F(UnifiedSyncGoldenTest,
       PresenceRequiresDistinctPageIdentityForEveryTarget) {
  for (const auto& value : cases()) {
    const auto& item = value.GetDict();
    if (item.FindInt("entity_type") !=
        static_cast<int>(EntityType::kRemoteTab)) {
      continue;
    }
    SCOPED_TRACE(*item.FindString("name"));
    auto payload = base::JSONReader::ReadDict(*item.FindString("payload"),
                                              base::JSON_PARSE_RFC);
    ASSERT_TRUE(payload);
    payload->Set("tree_node_id", *payload->FindString("id"));
    EXPECT_FALSE(Decodes(EntityType::kRemoteTab, *payload));
    payload->Set("tree_node_id", base::Value());
    EXPECT_FALSE(Decodes(EntityType::kRemoteTab, *payload));
    payload->Remove("tree_node_id");
    EXPECT_FALSE(Decodes(EntityType::kRemoteTab, *payload));
  }
}

// The tests below pin the Mac side of "Compatibility with older apps" in
// docs/SYNC.md (#73 points 1, 3, 4; follow-up on #21). The writer rule there
// depends on them: the Mac reader, too, keeps no value it does not know.
TEST_F(UnifiedSyncGoldenTest,
       WorkspaceReadsAnAdditionalValueButDoesNotKeepIt) {
  const base::DictValue* golden = Golden(EntityType::kWorkspace);
  ASSERT_TRUE(golden);
  auto payload = Payload(*golden);
  payload.Set("accent_secondary_argb", 1);
  std::string bytes;
  ASSERT_TRUE(base::JSONWriter::Write(base::Value(std::move(payload)), &bytes));
  SyncRecord decoded;
  ASSERT_TRUE(DeserializeRecord(EntityType::kWorkspace, bytes, &decoded));
  std::string encoded;
  ASSERT_TRUE(SerializeRecord(decoded, &encoded));
  // The additional value is gone and every field clock is unchanged: the
  // bytes equal the golden payload, so a peer would see equal clocks with
  // different bytes if this record were written back after a merge.
  EXPECT_EQ(*golden->FindString("payload"), encoded);
}

TEST_F(UnifiedSyncGoldenTest, SplitAndArchivePayloadsRejectAdditionalValues) {
  for (EntityType type :
       {EntityType::kSplitGroup, EntityType::kTabArchiveEntry}) {
    const base::DictValue* golden = Golden(type);
    ASSERT_TRUE(golden);
    SCOPED_TRACE(*golden->FindString("name"));
    auto payload = Payload(*golden);
    ASSERT_TRUE(Decodes(type, payload));
    payload.Set("additional_value", 1);
    EXPECT_FALSE(Decodes(type, payload));
  }
}

TEST_F(UnifiedSyncGoldenTest, ArchivePolicyOutOfRangeRejectsTheWorkspace) {
  const base::DictValue* golden = Golden(EntityType::kWorkspace);
  ASSERT_TRUE(golden);
  auto payload = Payload(*golden);
  ASSERT_TRUE(Decodes(EntityType::kWorkspace, payload));
  for (int policy : {-1, 5}) {
    payload.Set("archive_policy", policy);
    EXPECT_FALSE(Decodes(EntityType::kWorkspace, payload)) << policy;
  }
}

}  // namespace
}  // namespace ahoi::sync

// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/os_crypt/safe_storage_key_check.h"

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "crypto/hmac.h"

namespace ahoi::os_crypt {
namespace {

constexpr std::string_view kRecordPrefix = "v1:";
constexpr std::string_view kRecordLabel =
    "AhoiBrowser Safe Storage key check v1";
// The prefix and 64 hex digits.
constexpr size_t kRecordSize = 3 + 64;
// What the record says until the first key was handed out.
constexpr std::string_view kNoKeyYetRecord = "v1:none";

bool IsLowerHexDigit(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

bool IsWellFormedRecord(std::string_view record) {
  return record.size() == kRecordSize && record.starts_with(kRecordPrefix) &&
         std::ranges::all_of(record.substr(kRecordPrefix.size()),
                             &IsLowerHexDigit);
}

base::FilePath RecordPath(const base::FilePath& user_data_dir) {
  return user_data_dir.AppendASCII(kSafeStorageKeyCheckFilename);
}

bool WriteRecord(const base::FilePath& user_data_dir, std::string_view value) {
  return base::ImportantFileWriter::WriteFileAtomically(
      RecordPath(user_data_dir), base::StrCat({value, "\n"}));
}

}  // namespace

std::string SafeStorageKeyCheckValue(std::string_view secret) {
  return base::StrCat(
      {kRecordPrefix,
       base::HexEncodeLower(crypto::hmac::SignSha256(
           base::as_byte_span(secret), base::as_byte_span(kRecordLabel)))});
}

void MarkSafeStorageKeyPending(const base::FilePath& user_data_dir) {
  const std::string path = RecordPath(user_data_dir).value();
  const std::string temporary = path + ".new";
  const std::string contents = base::StrCat({kNoKeyYetRecord, "\n"});
  const int fd = HANDLE_EINTR(open(
      temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW,
      0600));
  if (fd < 0) {
    return;
  }
  const bool written =
      HANDLE_EINTR(write(fd, contents.data(), contents.size())) ==
      static_cast<ssize_t>(contents.size());
  const bool closed = IGNORE_EINTR(close(fd)) == 0;
  // Renamed only when complete, so the record is never half a marker.
  if (!written || !closed || rename(temporary.c_str(), path.c_str()) != 0) {
    unlink(temporary.c_str());
  }
}

bool IsSafeStorageKeyPending(const base::FilePath& user_data_dir) {
  const std::string path = RecordPath(user_data_dir).value();
  const int fd =
      HANDLE_EINTR(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
  if (fd < 0) {
    return false;
  }
  // Room for the marker, a line end and one byte more: a file that fills it
  // is longer than a marker.
  std::string contents(kNoKeyYetRecord.size() + 3, '\0');
  const ssize_t size = HANDLE_EINTR(read(fd, contents.data(), contents.size()));
  IGNORE_EINTR(close(fd));
  if (size <= 0 || static_cast<size_t>(size) >= contents.size()) {
    return false;
  }
  contents.resize(static_cast<size_t>(size));
  return base::TrimWhitespaceASCII(contents, base::TRIM_TRAILING) ==
         kNoKeyYetRecord;
}

SafeStorageKeyCheck CheckSafeStorageKey(const base::FilePath& user_data_dir,
                                        std::string_view secret,
                                        bool no_key_yet) {
  const std::string value = SafeStorageKeyCheckValue(secret);

  if (no_key_yet) {
    if (WriteRecord(user_data_dir, value)) {
      return SafeStorageKeyCheck::kRecorded;
    }
    PLOG(ERROR) << "Ahoi Safe Storage key check was not recorded";
    return IsSafeStorageKeyPending(user_data_dir)
               ? SafeStorageKeyCheck::kNotRecorded
               : SafeStorageKeyCheck::kUnverified;
  }

  const base::FilePath path = RecordPath(user_data_dir);
  std::string stored;
  // A record with its line end is at most two bytes longer than the record.
  if (base::ReadFileToStringWithMaxSize(path, &stored, kRecordSize + 2)) {
    const std::string_view record =
        base::TrimWhitespaceASCII(stored, base::TRIM_TRAILING);
    if (IsWellFormedRecord(record)) {
      return record == value ? SafeStorageKeyCheck::kMatches
                             : SafeStorageKeyCheck::kDiffers;
    }
  } else if (!base::PathExists(path)) {
    // A directory from before records existed: this secret is its record.
    if (WriteRecord(user_data_dir, value)) {
      return SafeStorageKeyCheck::kRecorded;
    }
    PLOG(WARNING) << "Ahoi Safe Storage key check was not recorded";
    return SafeStorageKeyCheck::kUnverified;
  }

  // The record is there but says nothing usable. It is left as it is: a
  // record that only could not be read this once must not be replaced by
  // whatever secret the item holds now.
  LOG(WARNING) << "Ahoi Safe Storage key check is unusable";
  return SafeStorageKeyCheck::kUnverified;
}

}  // namespace ahoi::os_crypt

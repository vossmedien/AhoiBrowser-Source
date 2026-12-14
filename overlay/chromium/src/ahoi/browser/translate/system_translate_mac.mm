// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/system_translate.h"

#import <AppKit/AppKit.h>
#include <dlfcn.h>

#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/translate/ahoi_translate_bridge.h"
#include "ahoi/browser/translate/translate_bridge.h"
#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"

namespace ahoi::translate {

namespace {

using ReplyCallback = base::OnceCallback<void(std::string)>;

// The request function of the bridge library, or null. The library sits next
// to the module that holds this code (the staged component runtime of a
// development build) or in the framework's Libraries directory (a release).
// It is never unloaded.
AhoiTranslateBridgeRequestFunction LoadRequestFunction() {
  if (!IsSystemTranslationSupported()) {
    return nullptr;
  }
  base::FilePath module_directory;
  if (!base::PathService::Get(base::DIR_MODULE, &module_directory)) {
    return nullptr;
  }
  const base::FilePath candidates[] = {
      module_directory.Append(AHOI_TRANSLATE_BRIDGE_LIBRARY_NAME),
      module_directory.Append("Libraries")
          .Append(AHOI_TRANSLATE_BRIDGE_LIBRARY_NAME),
  };
  for (const base::FilePath& candidate : candidates) {
    void* const library =
        dlopen(candidate.value().c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library) {
      continue;
    }
    const auto version = reinterpret_cast<AhoiTranslateBridgeVersionFunction>(
        dlsym(library, AHOI_TRANSLATE_BRIDGE_VERSION_SYMBOL));
    const auto request = reinterpret_cast<AhoiTranslateBridgeRequestFunction>(
        dlsym(library, AHOI_TRANSLATE_BRIDGE_REQUEST_SYMBOL));
    if (version && request &&
        version() == AHOI_TRANSLATE_BRIDGE_PROTOCOL_VERSION) {
      return request;
    }
    dlclose(library);
  }
  return nullptr;
}

// Runs on an arbitrary thread of the Swift runtime. `context` is the reply
// callback handed to the library; it posts to the sequence that asked.
void OnBridgeReply(void* context, const char* reply_json) {
  std::unique_ptr<ReplyCallback> reply(static_cast<ReplyCallback*>(context));
  std::move(*reply).Run(reply_json ? std::string(reply_json) : std::string());
}

// Runs on the library's sequence only, which also guards the one-time load.
void SendOnLibrarySequence(std::string request_json, ReplyCallback reply) {
  static const AhoiTranslateBridgeRequestFunction request =
      LoadRequestFunction();
  if (!request) {
    std::move(reply).Run(std::string());
    return;
  }
  request(request_json.c_str(), new ReplyCallback(std::move(reply)),
          &OnBridgeReply);
}

// Called on the browser's UI thread. Loading the library reads files, so
// requests go through a sequence that may block; the library itself answers
// from a thread of its own and never holds that sequence up.
void SendToLibrary(std::string request_json, ReplyCallback reply) {
  static base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>> runner(
      base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE}));
  (*runner)->PostTask(
      FROM_HERE,
      base::BindOnce(&SendOnLibrarySequence, std::move(request_json),
                     base::BindPostTaskToCurrentDefault(std::move(reply))));
}

}  // namespace

bool IsSystemTranslationSupported() {
  if (@available(macOS 26.0, *)) {
    return true;
  }
  return false;
}

TranslateBridge* GetSystemTranslateBridge() {
  static base::NoDestructor<std::unique_ptr<TranslateBridge>> bridge(
      CreateJsonTranslateBridge(base::BindRepeating(&SendToLibrary)));
  return bridge->get();
}

void OpenSystemTranslationLanguageSettings() {
  NSURL* const url = [NSURL
      URLWithString:
          @"x-apple.systempreferences:com.apple.Localization-Settings.extension"];
  [NSWorkspace.sharedWorkspace openURL:url];
}

}  // namespace ahoi::translate

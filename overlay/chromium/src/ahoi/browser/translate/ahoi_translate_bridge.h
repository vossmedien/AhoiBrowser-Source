// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_AHOI_TRANSLATE_BRIDGE_H_
#define AHOI_BROWSER_TRANSLATE_AHOI_TRANSLATE_BRIDGE_H_

#include <stdint.h>

// C interface of libahoi_translate_bridge.dylib, implemented in
// ahoi_translate_bridge.swift. The browser never links the library; it loads
// it on the first translation and looks these two symbols up by name.
//
// Requests and replies are UTF-8 JSON objects:
//
//   {"op":"prepare","sample":"…","hint":"en","target":"de"}
//     -> {"ok":true,"source":"en","status":"installed"}
//        status: installed | supported (can be downloaded) | unsupported
//     -> {"ok":false,"error":"language_unknown"}
//
//   {"op":"translate","source":"en","target":"de","texts":["…","…"]}
//     -> {"ok":true,"texts":["…","…"]}   same length and order
//     -> {"ok":false,"error":"not_installed","message":"…"}
//        error: not_installed | unsupported | nothing_to_translate | failed
//
// Anything else answers {"ok":false,"error":"bad_request"}.

#ifdef __cplusplus
extern "C" {
#endif

#define AHOI_TRANSLATE_BRIDGE_PROTOCOL_VERSION 1
#define AHOI_TRANSLATE_BRIDGE_LIBRARY_NAME "libahoi_translate_bridge.dylib"
#define AHOI_TRANSLATE_BRIDGE_VERSION_SYMBOL "AhoiTranslateBridgeVersion"
#define AHOI_TRANSLATE_BRIDGE_REQUEST_SYMBOL "AhoiTranslateBridgeRequest"

// `reply_json` is only valid during the call, which happens exactly once and
// on an arbitrary thread.
typedef void (*AhoiTranslateBridgeReply)(void* context, const char* reply_json);

typedef int32_t (*AhoiTranslateBridgeVersionFunction)(void);
typedef void (*AhoiTranslateBridgeRequestFunction)(
    const char* request_json,
    void* context,
    AhoiTranslateBridgeReply reply);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // AHOI_BROWSER_TRANSLATE_AHOI_TRANSLATE_BRIDGE_H_

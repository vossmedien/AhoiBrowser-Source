// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_frames.h"

#include <string>
#include <utility>

#include "ahoi/browser/control/control_text.h"
#include "url/gurl.h"
#include "base/values.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

constexpr size_t kMaxFrameIdBytes = 64;
// A page with more frames than this is listed up to the cap; `truncated` says
// so. Real pages stay far below it.
constexpr size_t kMaxListedFrames = 200;

std::string FrameId(content::RenderFrameHost& frame) {
  return frame.GetDevToolsFrameToken().ToString();
}

}  // namespace

content::RenderFrameHost* FindFrame(content::WebContents* contents,
                                    std::string_view frame_id) {
  if (!contents || frame_id.empty() || frame_id.size() > kMaxFrameIdBytes) {
    return nullptr;
  }
  content::RenderFrameHost* found = nullptr;
  contents->GetPrimaryMainFrame()->ForEachRenderFrameHost(
      [&found, frame_id](content::RenderFrameHost* frame) {
        if (!found && FrameId(*frame) == frame_id) {
          found = frame;
        }
      });
  return found;
}

std::optional<ControlResult> CheckFrameOrigin(const url::Origin& top,
                                              const url::Origin& frame,
                                              const ScopeSet& scopes) {
  if (frame.IsSameOriginWith(top) || scopes.Has(Scope::kPageScript)) {
    return std::nullopt;
  }
  return ControlResult::Error(
      "scope_denied",
      "the frame has a foreign origin; reading it requires page_script");
}

std::optional<ControlResult> CheckFrameAccess(content::WebContents* contents,
                                              const ControlParams& params,
                                              const ScopeSet& scopes) {
  const base::Value* value = params.Find("frameId");
  if (!value) {
    return std::nullopt;
  }
  const std::string* frame_id = value->GetIfString();
  if (!frame_id || frame_id->empty() || frame_id->size() > kMaxFrameIdBytes) {
    return ControlResult::Error("invalid_params",
                                "frameId must be an id from page.frames");
  }
  content::RenderFrameHost* frame = FindFrame(contents, *frame_id);
  if (!frame) {
    return ControlResult::Error("not_found",
                                "frameId does not name a frame of this tab");
  }
  if (frame->IsCrossProcessSubframe()) {
    return ControlResult::Error(
        "unsupported", "the frame runs in another process and cannot be read");
  }
  return CheckFrameOrigin(
      contents->GetPrimaryMainFrame()->GetLastCommittedOrigin(),
      frame->GetLastCommittedOrigin(), scopes);
}

ControlResult ListFrames(content::WebContents* contents,
                         const ControlParams&,
                         const ScopeSet& scopes) {
  if (!contents) {
    return ControlResult::Error("not_found", "the tab has no page");
  }
  content::RenderFrameHost* main = contents->GetPrimaryMainFrame();
  const url::Origin top = main->GetLastCommittedOrigin();
  const bool full_urls = scopes.Has(Scope::kPageScript);
  base::ListValue frames;
  bool truncated = false;
  main->ForEachRenderFrameHost([&](content::RenderFrameHost* frame) {
    if (frames.size() >= kMaxListedFrames) {
      truncated = true;
      return;
    }
    base::DictValue entry;
    entry.Set("frameId", FrameId(*frame));
    if (content::RenderFrameHost* parent = frame->GetParent()) {
      entry.Set("parentFrameId", FrameId(*parent));
    }
    const url::Origin origin = frame->GetLastCommittedOrigin();
    const bool same_origin = origin.IsSameOriginWith(top);
    const GURL& url = frame->GetLastCommittedURL();
    entry.Set("url", full_urls || same_origin ? url.spec()
                                              : UrlWithoutQuery(url));
    entry.Set("origin", origin.Serialize());
    entry.Set("sameOrigin", same_origin);
    entry.Set("outOfProcess", frame->IsCrossProcessSubframe());
    frames.Append(std::move(entry));
  });
  base::DictValue result;
  result.Set("frames", std::move(frames));
  result.Set("truncated", truncated);
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control

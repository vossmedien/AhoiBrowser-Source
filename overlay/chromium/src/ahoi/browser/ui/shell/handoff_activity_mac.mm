// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/handoff_activity_mac.h"

#import <Foundation/Foundation.h>

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/ui/shell/handoff_activity.h"
#include "base/apple/foundation_util.h"
#include "base/strings/sys_string_conversions.h"

namespace ahoi::handoff {

namespace {

std::optional<std::string> StringValue(NSDictionary* info, NSString* key) {
  NSString* value = base::apple::ObjCCast<NSString>(info[key]);
  if (!value) {
    return std::nullopt;
  }
  return base::SysNSStringToUTF8(value);
}

// A JSON-like integer only: NSNumber also boxes booleans and fractions.
std::optional<int> IntValue(NSDictionary* info, NSString* key) {
  NSNumber* value = base::apple::ObjCCast<NSNumber>(info[key]);
  if (!value ||
      CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID() ||
      value.doubleValue != static_cast<double>(value.intValue)) {
    return std::nullopt;
  }
  return value.intValue;
}

}  // namespace

bool IsTabActivityType(NSString* activity_type) {
  return [activity_type isEqualToString:@(kTabActivityType)];
}

bool ContinueTabActivity(NSUserActivity* activity,
                         navigation::ExternalUrlFallback fallback) {
  if (!activity || !IsTabActivityType(activity.activityType)) {
    return false;
  }
  NSDictionary* info = base::apple::ObjCCast<NSDictionary>(activity.userInfo);
  TabActivity input{
      .activity_type = kTabActivityType,
      .webpage_url = activity.webpageURL
                         ? GURL(base::SysNSStringToUTF8(
                               activity.webpageURL.absoluteString))
                         : GURL(),
      .version = IntValue(info, @"v"),
      .url = StringValue(info, @"url"),
      .workspace_id = StringValue(info, @"workspaceID")};
  const std::optional<TabTarget> target = ResolveTabActivity(input);
  if (!target) {
    return false;
  }
  return navigation::OpenHandoffUrl(target->url, target->workspace_hint,
                                    std::move(fallback));
}

}  // namespace ahoi::handoff

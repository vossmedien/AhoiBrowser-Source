// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/read_actions.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/memory/tab_sleeping.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/base64.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/channel_info.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "components/version_info/version_info.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/base_window.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace ahoi::control {
namespace {

// Prefix of the process-local fallback id for a tab that has no durable node
// yet. It matches the stable id the command service publishes, so both surfaces
// name the same tab.
constexpr char kRuntimeIdPrefix[] = "runtime:";

ControlResult MakeError(ErrorCode code, std::string message) {
  return ControlResult::Error(ErrorCodeToString(code), std::move(message));
}

// The bridge of the window's own profile. Null for an off-the-record window:
// the factory is original-profile only, so incognito state is never read
// through the regular profile's bridge.
SessionBridge* BridgeFor(BrowserWindowInterface* browser) {
  if (!browser) {
    return nullptr;
  }
  return SessionBridgeFactory::GetForProfile(browser->GetProfile());
}

// One window identity for the whole protocol: the bridge's durable window UUID
// for a tracked normal window, a session-scoped fallback otherwise.
std::string WindowIdForBrowser(BrowserWindowInterface* browser,
                               SessionBridge* bridge) {
  if (bridge) {
    if (std::optional<base::Uuid> window_id = bridge->GetWindowId(browser)) {
      return window_id->AsLowercaseString();
    }
  }
  return base::StrCat(
      {"session:", base::NumberToString(browser->GetSessionID().id())});
}

// Stable tab id: the shared tree node for saved and temporary pages, the
// published runtime id for a tab the bridge does not track yet.
std::string TabIdFor(SessionBridge* bridge, tabs::TabInterface* tab) {
  if (bridge) {
    if (std::optional<base::Uuid> node_id =
            bridge->FindSharedTreeNodeIdForTab(tab)) {
      return node_id->AsLowercaseString();
    }
  }
  return base::StrCat(
      {kRuntimeIdPrefix, base::NumberToString(tab->GetHandle().raw_value())});
}

base::DictValue BoundsToDict(const gfx::Rect& bounds) {
  base::DictValue value;
  value.Set("x", bounds.x());
  value.Set("y", bounds.y());
  value.Set("width", bounds.width());
  value.Set("height", bounds.height());
  return value;
}

// The window title lives on the Views delegate; BaseWindow exposes none.
std::string WindowTitleFor(BrowserWindowInterface* browser) {
  const ui::BaseWindow* window = browser->GetWindow();
  if (!window) {
    return std::string();
  }
  views::Widget* widget =
      views::Widget::GetWidgetForNativeWindow(window->GetNativeWindow());
  if (!widget || !widget->widget_delegate()) {
    return std::string();
  }
  return base::UTF16ToUTF8(widget->widget_delegate()->GetWindowTitle());
}

std::string ProductVersion() {
  std::string product(version_info::GetProductName());
#if defined(AHOI_DISPLAY_VERSION)
  product.append(" ");
  product.append(AHOI_DISPLAY_VERSION);
#endif
  return product;
}

// The pane position inside the tab's split, or null when the tab is not a split
// member or the split disappeared between the two lookups.
base::Value PaneIndexFor(TabStripModel* model,
                         const split_tabs::SplitTabId& split_id,
                         tabs::TabInterface* tab) {
  split_tabs::SplitTabData* split = model->GetSplitData(split_id);
  if (!split) {
    return base::Value();
  }
  const std::vector<tabs::TabInterface*> panes = split->ListTabs();
  for (size_t index = 0; index < panes.size(); ++index) {
    if (panes[index] == tab) {
      return base::Value(static_cast<int>(index));
    }
  }
  return base::Value();
}

// Portable window kinds. DevTools and picture-in-picture windows only exist on
// desktop builds and report "other"; a client filters them out by that value.
const char* WindowTypeName(BrowserWindowInterface::Type type) {
  switch (type) {
    case BrowserWindowInterface::TYPE_NORMAL:
      return "normal";
    case BrowserWindowInterface::TYPE_POPUP:
      return "popup";
    case BrowserWindowInterface::TYPE_APP:
      return "app";
    case BrowserWindowInterface::TYPE_APP_POPUP:
      return "appPopup";
    default:
      return "other";
  }
}

base::DictValue NodeToDict(const tab_tree::TreeNode& node) {
  base::DictValue value;
  value.Set("id", node.id.AsLowercaseString());
  value.Set("title", base::UTF16ToUTF8(node.title));
  value.Set("type", node.type == tab_tree::TreeNodeType::kFolder ? "folder"
                                                                 : "savedPage");
  // Temporary pages are live tabs that the tree carries without a saved row;
  // they stay visible here so a client can match `tab.list` ids. Only a page
  // row that is not temporary is a saved page.
  value.Set("saved",
            node.type == tab_tree::TreeNodeType::kSavedPage &&
                !node.is_temporary);
  value.Set("url", node.url.is_valid() ? node.url.possibly_invalid_spec()
                                       : std::string());
  return value;
}

}  // namespace

ControlResult AppInfo(Profile* profile) {
  if (!profile) {
    return MakeError(ErrorCode::kInvalidParams, "app.info needs a profile");
  }

  PrefService* prefs = profile->GetPrefs();
  base::DictValue value;
  value.Set("product", ProductVersion());
  value.Set("chromium", std::string(version_info::GetVersionNumber()));
  value.Set("protocol", kProtocol);
  value.Set("profilePath", profile->GetPath().AsUTF8Unsafe());
  value.Set("channel",
            chrome::GetChannelName(chrome::WithExtendedStable(true)));
  value.Set("controlEnabled", prefs && IsControlEnabled(*prefs));
  // Server-owned state: the connection count and the state revision are filled
  // in by the control server, which alone may assign revisions.
  value.Set("connectedClients", 0);
  value.Set("revision", kInitialRevision);
  return ControlResult::Success(std::move(value));
}

ControlResult AppScreenshot(BrowserWindowInterface* browser,
                            const ControlParams& params) {
  if (!browser) {
    return MakeError(ErrorCode::kInvalidParams,
                     "app.screenshot needs a window");
  }
  if (const std::string* format = params.FindString("format")) {
    if (*format != "png") {
      return MakeError(ErrorCode::kInvalidParams,
                       "app.screenshot only supports format \"png\"");
    }
  }
  if (const std::string* requested = params.FindString("windowId")) {
    if (!requested->empty() && FindWindowById(*requested) != browser) {
      return MakeError(ErrorCode::kNotFound,
                       "window is not open any more");
    }
  }

  const ui::BaseWindow* window = browser->GetWindow();
  if (!window) {
    return MakeError(ErrorCode::kNotFound, "window has no native window");
  }
  views::Widget* widget =
      views::Widget::GetWidgetForNativeWindow(window->GetNativeWindow());
  if (!widget) {
    return MakeError(ErrorCode::kUnsupported,
                     "window is not a native Views widget");
  }
  views::View* root = widget->GetRootView();
  if (!root) {
    return MakeError(ErrorCode::kInternal, "window has no root view");
  }
  const gfx::Size size = root->size();
  if (size.IsEmpty()) {
    return MakeError(ErrorCode::kConflict,
                     "window has no laid out surface yet");
  }

  // Paint the window's own view tree into a bitmap through the same recording
  // path the compositor uses. This is the only synchronous capture in the
  // checkout that needs neither the asynchronous ui::GrabWindowSnapshot path
  // nor screen-recording permission.
  SkBitmap bitmap;
  {
    ui::CanvasPainter painter(&bitmap, size, /*device_scale_factor=*/1.0f,
                              SK_ColorTRANSPARENT, /*is_pixel_canvas=*/false);
    widget->OnNativeWidgetPaint(painter.context());
  }
  if (bitmap.isNull() || bitmap.empty()) {
    return MakeError(ErrorCode::kInternal, "window capture produced no pixels");
  }

  std::optional<std::vector<uint8_t>> png = gfx::PNGCodec::EncodeBGRASkBitmap(
      bitmap, /*discard_transparency=*/false);
  if (!png || png->empty()) {
    return MakeError(ErrorCode::kInternal, "PNG encoding failed");
  }

  base::DictValue value;
  value.Set("windowId", WindowIdForBrowser(browser, BridgeFor(browser)));
  value.Set("dataBase64", base::Base64Encode(*png));
  value.Set("width", bitmap.width());
  value.Set("height", bitmap.height());
  return ControlResult::Success(std::move(value));
}

ControlResult WindowList() {
  base::ListValue windows;
  if (GlobalBrowserCollection* collection =
          GlobalBrowserCollection::GetInstance()) {
    collection->ForEach(
        [&windows](BrowserWindowInterface* browser) {
          if (!browser || browser->IsDeleteScheduled()) {
            return true;
          }
          const ui::BaseWindow* window = browser->GetWindow();
          if (!window) {
            return true;
          }
          SessionBridge* bridge = BridgeFor(browser);
          base::DictValue entry;
          entry.Set("id", WindowIdForBrowser(browser, bridge));
          entry.Set("title", WindowTitleFor(browser));
          entry.Set("type", WindowTypeName(browser->GetType()));
          entry.Set("bounds", BoundsToDict(window->GetBounds()));
          const std::optional<base::Uuid> workspace =
              bridge ? bridge->GetActiveWorkspaceForWindow(browser)
                     : std::nullopt;
          if (workspace) {
            entry.Set("workspaceId", workspace->AsLowercaseString());
          } else {
            entry.Set("workspaceId", base::Value());
          }
          entry.Set("isPrivate", browser->GetProfile()->IsOffTheRecord());
          entry.Set("focused", window->IsActive());
          windows.Append(std::move(entry));
          return true;
        },
        BrowserCollection::Order::kCreation);
  }

  base::DictValue value;
  value.Set("windows", std::move(windows));
  return ControlResult::Success(std::move(value));
}

ControlResult WorkspaceList(SessionBridge* bridge,
                            BrowserWindowInterface* browser) {
  if (!browser) {
    return MakeError(ErrorCode::kInvalidParams,
                     "workspace.list needs a window");
  }

  base::ListValue workspaces;
  // Workspaces belong to the regular profile, and the factory redirects an OTR
  // profile to it. An incognito window has none, so its list stays empty
  // instead of showing the regular profile's workspaces.
  if (browser->GetProfile()->IsOffTheRecord()) {
    base::DictValue value;
    value.Set("workspaces", std::move(workspaces));
    return ControlResult::Success(std::move(value));
  }

  WorkspaceService* service =
      WorkspaceServiceFactory::GetForProfile(browser->GetProfile());
  if (service) {
    std::map<base::Uuid, int> tab_counts;
    if (TabStripModel* model = browser->GetTabStripModel(); model && bridge) {
      for (int index = 0; index < model->count(); ++index) {
        tabs::TabInterface* tab = model->GetTabAtIndex(index);
        if (!tab) {
          continue;
        }
        if (std::optional<base::Uuid> workspace_id =
                bridge->GetWorkspaceForTab(tab)) {
          ++tab_counts[*workspace_id];
        }
      }
    }
    const std::optional<base::Uuid> active =
        bridge ? bridge->GetActiveWorkspaceForWindow(browser) : std::nullopt;

    int order = 0;
    for (const tab_tree::Workspace& workspace : service->ordered_workspaces()) {
      if (workspace.tombstone) {
        continue;
      }
      base::DictValue entry;
      entry.Set("id", workspace.id.AsLowercaseString());
      entry.Set("name", base::UTF16ToUTF8(workspace.name));
      entry.Set("active", active == workspace.id);
      entry.Set("order", order);
      const auto count = tab_counts.find(workspace.id);
      entry.Set("tabCount", count == tab_counts.end() ? 0 : count->second);
      workspaces.Append(std::move(entry));
      ++order;
    }
  }

  base::DictValue value;
  value.Set("workspaces", std::move(workspaces));
  return ControlResult::Success(std::move(value));
}

ControlResult TabList(TabStripModel* model,
                      SessionBridge* bridge,
                      BrowserWindowInterface* browser) {
  if (!model || !browser) {
    return MakeError(ErrorCode::kInvalidParams, "tab.list needs a window");
  }

  tabs::TabInterface* active_tab = model->GetActiveTab();
  base::ListValue tabs;
  for (int index = 0; index < model->count(); ++index) {
    tabs::TabInterface* tab = model->GetTabAtIndex(index);
    if (!tab) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();

    base::DictValue entry;
    entry.Set("id", TabIdFor(bridge, tab));
    entry.Set("title",
              contents ? base::UTF16ToUTF8(contents->GetTitle())
                       : std::string());
    entry.Set("url", contents ? contents->GetLastCommittedURL()
                                    .possibly_invalid_spec()
                              : std::string());
    entry.Set("index", index);
    entry.Set("active", tab == active_tab);
    entry.Set("pinned", model->IsTabPinned(index));
    entry.Set("saved", bridge && bridge->FindTreeNodeIdForTab(tab).has_value());
    entry.Set("sleeping", memory::IsTabSleeping(tab));
    const std::optional<base::Uuid> workspace_id =
        bridge ? bridge->GetWorkspaceForTab(tab) : std::nullopt;
    if (workspace_id) {
      entry.Set("workspaceId", workspace_id->AsLowercaseString());
    } else {
      entry.Set("workspaceId", base::Value());
    }
    if (std::optional<split_tabs::SplitTabId> split_id =
            model->GetSplitForTab(index)) {
      entry.Set("splitId", split_id->ToString());
      entry.Set("paneIndex", PaneIndexFor(model, *split_id, tab));
    } else {
      entry.Set("splitId", base::Value());
      entry.Set("paneIndex", base::Value());
    }
    tabs.Append(std::move(entry));
  }

  SessionBridge* effective_bridge = bridge ? bridge : BridgeFor(browser);
  base::DictValue value;
  value.Set("windowId", WindowIdForBrowser(browser, effective_bridge));
  value.Set("tabs", std::move(tabs));
  return ControlResult::Success(std::move(value));
}

ControlResult TreeSnapshot(SessionBridge* bridge,
                           BrowserWindowInterface* browser) {
  if (!browser) {
    return MakeError(ErrorCode::kInvalidParams,
                     "tree.snapshot needs a window");
  }

  base::ListValue workspaces;
  // See workspace.list: an incognito window has no page tree.
  if (browser->GetProfile()->IsOffTheRecord()) {
    base::DictValue value;
    value.Set("workspaces", std::move(workspaces));
    return ControlResult::Success(std::move(value));
  }

  WorkspaceService* service =
      WorkspaceServiceFactory::GetForProfile(browser->GetProfile());
  tab_tree::TabTreeStore* store = bridge ? bridge->tab_tree_store() : nullptr;
  if (service && store) {
    tab_tree::TabTreeSnapshot snapshot;
    const tab_tree::TabTreeStore::Result result =
        store->ExportSnapshot(&snapshot);
    if (result == tab_tree::TabTreeStore::Result::kNotInitialized) {
      return MakeError(ErrorCode::kUnsupported,
                       "the page tree is not ready yet");
    }
    if (result != tab_tree::TabTreeStore::Result::kOk) {
      return MakeError(ErrorCode::kInternal, "the page tree could not be read");
    }

    // Workspace order and names come from the same runtime authority as
    // workspace.list, so both tools agree (AC-08).
    for (const tab_tree::Workspace& workspace : service->ordered_workspaces()) {
      if (workspace.tombstone) {
        continue;
      }
      base::DictValue entry;
      entry.Set("id", workspace.id.AsLowercaseString());
      entry.Set("name", base::UTF16ToUTF8(workspace.name));
      entry.Set("nodes", BuildNodeTree(snapshot.nodes, workspace.id));
      workspaces.Append(std::move(entry));
    }
  }

  base::DictValue value;
  value.Set("workspaces", std::move(workspaces));
  return ControlResult::Success(std::move(value));
}

std::string WindowIdFor(BrowserWindowInterface* browser) {
  return WindowIdForBrowser(browser, BridgeFor(browser));
}

BrowserWindowInterface* FindWindowById(std::string_view window_id) {
  if (window_id.empty()) {
    return nullptr;
  }
  GlobalBrowserCollection* collection = GlobalBrowserCollection::GetInstance();
  if (!collection) {
    return nullptr;
  }

  BrowserWindowInterface* found = nullptr;
  collection->ForEach(
      [&found, window_id](BrowserWindowInterface* browser) {
        if (!browser || browser->IsDeleteScheduled()) {
          return true;
        }
        // window.create answers before the bridge registers the window, so
        // its provisional session id must keep resolving afterwards.
        const std::string session_id = base::StrCat(
            {"session:", base::NumberToString(browser->GetSessionID().id())});
        if (window_id != session_id &&
            WindowIdForBrowser(browser, BridgeFor(browser)) != window_id) {
          return true;
        }
        found = browser;
        return false;
      },
      BrowserCollection::Order::kCreation);
  return found;
}

base::ListValue BuildNodeTree(const std::vector<tab_tree::TreeNode>& nodes,
                              const base::Uuid& workspace_id) {
  std::vector<const tab_tree::TreeNode*> selected;
  std::map<base::Uuid, const tab_tree::TreeNode*> by_id;
  for (const tab_tree::TreeNode& node : nodes) {
    if (node.tombstone || node.workspace_id != workspace_id) {
      continue;
    }
    selected.push_back(&node);
    by_id[node.id] = &node;
  }

  // Siblings in TabTreeStore's `ORDER BY sort_key,id`, so the snapshot matches
  // the sidebar without a second ordering rule.
  std::sort(selected.begin(), selected.end(),
            [](const tab_tree::TreeNode* left,
               const tab_tree::TreeNode* right) {
              if (left->sort_key != right->sort_key) {
                return left->sort_key < right->sort_key;
              }
              return left->id < right->id;
            });

  // Depth per row: its ancestors inside the snapshot. A missing parent or a
  // cycle makes the row a workspace root, so no page is hidden, and a row below
  // such a root still counts deeper, so it is serialized before its parent.
  std::map<base::Uuid, size_t> depth;
  std::set<base::Uuid> forced_roots;
  for (const tab_tree::TreeNode* node : selected) {
    size_t level = 0;
    const tab_tree::TreeNode* current = node;
    while (current->parent_id) {
      const auto parent = by_id.find(*current->parent_id);
      if (parent == by_id.end()) {
        break;
      }
      current = parent->second;
      ++level;
      if (level > selected.size()) {
        level = 0;
        forced_roots.insert(node->id);
        break;
      }
    }
    depth[node->id] = level;
  }

  // Deepest rows first, so a parent's children are complete before the parent
  // is serialized. Stable order keeps the sort_key order of siblings, and no
  // recursion is needed for unlimited nesting.
  std::vector<const tab_tree::TreeNode*> bottom_up = selected;
  std::stable_sort(bottom_up.begin(), bottom_up.end(),
                   [&depth](const tab_tree::TreeNode* left,
                            const tab_tree::TreeNode* right) {
                     return depth[left->id] > depth[right->id];
                   });

  base::ListValue roots;
  std::map<base::Uuid, base::ListValue> pending_children;
  for (const tab_tree::TreeNode* node : bottom_up) {
    base::DictValue entry = NodeToDict(*node);
    auto children = pending_children.find(node->id);
    if (children != pending_children.end()) {
      entry.Set("children", std::move(children->second));
      pending_children.erase(children);
    } else {
      entry.Set("children", base::ListValue());
    }

    if (node->parent_id && !forced_roots.contains(node->id) &&
        by_id.contains(*node->parent_id)) {
      pending_children[*node->parent_id].Append(std::move(entry));
    } else {
      roots.Append(std::move(entry));
    }
  }
  return roots;
}

}  // namespace ahoi::control

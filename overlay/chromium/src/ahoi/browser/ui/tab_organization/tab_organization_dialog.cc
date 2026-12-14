// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/tab_organization/tab_organization_dialog.h"

#include <tuple>
#include <unordered_map>
#include <utility>

#include "ahoi/browser/ui/dialog_style.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/grit/generated_resources.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/simple_combobox_model.h"
#include "ui/base/models/table_model.h"
#include "ui/base/models/table_model_observer.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/table/table_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_observer.h"

namespace ahoi::tab_organization {
namespace {

enum Column { kFolder = 0, kPage = 1, kState = 2 };

std::u16string Text(int id) {
  return l10n_util::GetStringUTF16(id);
}

int StatusMessage(Status status) {
  switch (status) {
    case Status::kInvalidSnapshot:
    case Status::kIncompleteSplits:
      return IDS_AHOI_TIDY_INCOMPLETE;
    case Status::kInvalidSelection:
      return IDS_AHOI_TIDY_INVALID_SELECTION;
    case Status::kInvalidFolderName:
      return IDS_AHOI_TIDY_NAME_REQUIRED;
    case Status::kNoPages:
      return IDS_AHOI_TIDY_NO_PAGES;
    case Status::kPartialSplit:
      return IDS_AHOI_TIDY_PARTIAL_SPLIT;
    case Status::kWebsiteUnavailable:
      return IDS_AHOI_TIDY_WEBSITE_UNAVAILABLE;
    case Status::kStale:
      return IDS_AHOI_TIDY_STALE;
    case Status::kOk:
      return IDS_AHOI_TIDY_READY;
  }
}

class TabOrganizationDialog final : public views::BubbleDialogDelegate,
                                    public views::TextfieldController,
                                    public ui::TableModel,
                                    public views::ViewObserver {
 public:
  TabOrganizationDialog(views::View* anchor,
                        Snapshot snapshot,
                        Request request,
                        CaptureCallback capture,
                        CommitCallback commit,
                        base::RepeatingClosure request_close)
      : views::BubbleDialogDelegate(anchor, views::BubbleBorder::FLOAT,
                                    views::BubbleBorder::DIALOG_SHADOW,
                                    /*autosize=*/true),
        initial_context_(snapshot.context),
        request_(std::move(request)),
        capture_(std::move(capture)),
        commit_(std::move(commit)),
        request_close_(std::move(request_close)) {
    SetTitle(Text(IDS_AHOI_TIDY_TITLE));
    SetButtons(static_cast<int>(ui::mojom::DialogButton::kOk) |
               static_cast<int>(ui::mojom::DialogButton::kCancel));
    SetButtonLabel(ui::mojom::DialogButton::kOk, Text(IDS_AHOI_TIDY_APPLY));
    SetButtonLabel(ui::mojom::DialogButton::kCancel,
                   Text(IDS_AHOI_DIALOG_CANCEL));
    SetAcceptCallbackWithClose(base::BindRepeating(
        [](base::WeakPtr<TabOrganizationDialog> dialog) {
          return dialog ? dialog->Confirm() : false;
        },
        weak_ptr_factory_.GetWeakPtr()));
    SetCancelCallbackWithClose(base::BindRepeating(
        [](base::WeakPtr<TabOrganizationDialog> dialog) {
          if (dialog) {
            auto close = dialog->request_close_;
            close.Run();
          }
          return false;
        },
        weak_ptr_factory_.GetWeakPtr()));
    set_close_on_deactivate(false);
    SetBackgroundColor(visual_style::kChromeSurface);
    dialog_style::ApplyDialogFrame(*this, visual_style::kAuthDialogWidth);

    auto contents = std::make_unique<views::View>();
    contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(),
        visual_style::kDialogLabelSpacing));
    auto* explanation = contents->AddChildView(std::make_unique<views::Label>(
        Text(IDS_AHOI_TIDY_EXPLANATION)));
    explanation->SetMultiLine(true);
    explanation->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    explanation->SetEnabledColor(visual_style::kMutedText);

    std::vector<ui::SimpleComboboxModel::Item> rules;
    rules.emplace_back(Text(IDS_AHOI_TIDY_NAMED_RULE));
    rules.emplace_back(Text(IDS_AHOI_TIDY_WEBSITE_RULE));
    rule_ = contents->AddChildView(std::make_unique<views::Combobox>(
        std::make_unique<ui::SimpleComboboxModel>(std::move(rules))));
    rule_->GetViewAccessibility().SetName(Text(IDS_AHOI_TIDY_RULE));
    rule_->SetSelectedIndex(request_.rule == Rule::kNamedFolder ? 0 : 1);
    rule_->SetCallback(base::BindRepeating(&TabOrganizationDialog::RuleChanged,
                                          weak_ptr_factory_.GetWeakPtr()));
    dialog_style::StyleFocusRing(*rule_);
    name_ = contents->AddChildView(std::make_unique<views::Textfield>());
    name_->SetText(request_.folder_name);
    name_->SetPlaceholderText(Text(IDS_AHOI_DIALOG_GROUP_NAME_PLACEHOLDER));
    name_->GetViewAccessibility().SetName(
        Text(IDS_AHOI_DIALOG_GROUP_NAME_PLACEHOLDER));
    name_->SetEnabled(request_.rule == Rule::kNamedFolder);
    name_->SetController(this);
    dialog_style::StyleDialogField(*name_);

    refresh_ = contents->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&TabOrganizationDialog::Refresh,
                            weak_ptr_factory_.GetWeakPtr()),
        Text(IDS_AHOI_TIDY_REFRESH)));
    dialog_style::StyleDialogButton(*refresh_);
    status_ = contents->AddChildView(std::make_unique<views::Label>());
    status_->SetMultiLine(true);
    status_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    status_->SetEnabledColor(visual_style::kMutedText);

    std::vector<ui::TableColumn> columns;
    for (auto [id, title, percent] : {
             std::tuple{kFolder, IDS_AHOI_TIDY_FOLDER_COLUMN, 0.35f},
             std::tuple{kPage, IDS_AHOI_TIDY_PAGE_COLUMN, 0.40f},
             std::tuple{kState, IDS_AHOI_TIDY_STATE_COLUMN, 0.25f}}) {
      // The convenience constructor localizes its ID as a string resource.
      // Keep model IDs separate; default width -1 enables percentage sizing.
      auto& column = columns.emplace_back();
      column.id = id;
      column.title = Text(title);
      column.percent = percent;
      column.sortable = false;
    }
    auto table = std::make_unique<views::TableView>(
        this, columns, views::TableType::kTextOnly, /*single_selection=*/true);
    table_ = table.get();
    table_->GetViewAccessibility().SetName(Text(IDS_AHOI_TIDY_PREVIEW));
    auto scroll = views::TableView::CreateScrollViewWithTable(std::move(table));
    viewport_observation_.Observe(table_->parent());
    scroll->ClipHeightTo(visual_style::kDeveloperCookieListEditorMaximumHeight,
                         visual_style::kDeveloperCookieListMaximumHeight);
    contents->AddChildView(std::move(scroll));
    contents_observation_.Observe(contents.get());
    SetInitiallyFocusedView(request_.rule == Rule::kNamedFolder
                                ? static_cast<views::View*>(name_.get())
                                : static_cast<views::View*>(rule_.get()));
    SetContentsView(std::move(contents));
    Rebuild(std::move(snapshot));
  }

  ~TabOrganizationDialog() override { DetachViews(); }

 private:
  struct Row {
    size_t folder;
    raw_ptr<const Page> page;
    bool split;
  };

  size_t RowCount() const override { return rows_.size(); }

  std::u16string GetText(size_t row, int column) const override {
    const Row& item = rows_.at(row);
    if (column == kFolder) {
      return folder_labels_[item.folder];
    }
    const Page& page = *item.page;
    if (column == kPage) {
      const GURL& url = page.original.url;
      return base::StrCat({page.original.title, u" — ",
                           base::UTF8ToUTF16(url.has_host() ? url.host()
                                                          : url.scheme())});
    }
    std::u16string state = Text(page.original.is_temporary
                                   ? IDS_AHOI_TIDY_TEMPORARY
                                   : IDS_AHOI_TIDY_SAVED);
    if (item.split) {
      state += u" · " + Text(IDS_AHOI_TIDY_SPLIT);
    }
    if (page.exact_url_duplicate) {
      state += u" · " + Text(IDS_AHOI_TIDY_DUPLICATE);
    }
    return state;
  }

  std::u16string GetTooltip(size_t row) const override {
    return base::StrCat({GetText(row, kFolder), u"\n", GetText(row, kPage),
                         u"\n", GetText(row, kState)});
  }

  void SetObserver(ui::TableModelObserver* observer) override {
    table_observer_ = observer;
  }

  void OnViewHierarchyWillBeDeleted(views::View*) override {
    DetachViews();
  }

  void OnChildViewRemoved(views::View*, views::View*) override {
    // The owner can empty the contents before destroying the Widget. Views
    // notifies before deleting the removed child; waiting for the contents
    // destructor would leave dangling pointers to its already deleted children.
    DetachViews();
  }

  void OnViewBoundsChanged(views::View* viewport) override {
    if (!table_ || !viewport_observation_.IsObservingSource(viewport)) {
      return;
    }
    const int width = viewport->GetContentsBounds().width();
    if (width <= 0) {
      return;
    }
    // TableView caches the outer ScrollView width when sizing columns. The
    // viewport can grow during layout without that outer width changing.
    const int folder_width = width * 35 / 100;
    const int page_width = width * 40 / 100;
    table_->SetVisibleColumnWidth(kFolder, folder_width);
    table_->SetVisibleColumnWidth(kPage, page_width);
    table_->SetVisibleColumnWidth(kState, width - folder_width - page_width);
  }

  void DetachViews() {
    contents_observation_.Reset();
    viewport_observation_.Reset();
    weak_ptr_factory_.InvalidateWeakPtrs();
    if (name_) {
      name_->SetController(nullptr);
    }
    if (table_) {
      table_->SetModel(nullptr);
    }
    table_ = nullptr;
    rule_ = nullptr;
    name_ = nullptr;
    status_ = nullptr;
    refresh_ = nullptr;
  }

  void ClearPreview() {
    rows_.clear();
    folder_labels_.clear();
    proposal_.reset();
    if (table_observer_) {
      table_observer_->OnModelChanged();
    }
    SetButtonEnabled(ui::mojom::DialogButton::kOk, false);
  }

  void Message(int id) {
    name_->SetInvalid(id == IDS_AHOI_TIDY_NAME_REQUIRED);
    status_->SetEnabledColor(id == IDS_AHOI_TIDY_READY ||
                                    id == IDS_AHOI_TIDY_REFRESH_REQUIRED
                                ? visual_style::kMutedText
                                : visual_style::kErrorText);
    const std::u16string text = Text(id);
    if (status_->GetText() == text) {
      return;
    }
    status_->SetText(text);
    status_->GetViewAccessibility().AnnounceAlert(status_->GetText());
  }

  void ContentsChanged(views::Textfield*,
                       const std::u16string& value) override {
    request_.folder_name = value;
    ClearPreview();
    Message(IDS_AHOI_TIDY_REFRESH_REQUIRED);
  }

  void RuleChanged() {
    request_.rule = rule_->GetSelectedIndex().value_or(0) == 0
                        ? Rule::kNamedFolder
                        : Rule::kWebsite;
    name_->SetEnabled(request_.rule == Rule::kNamedFolder);
    ClearPreview();
    Message(IDS_AHOI_TIDY_REFRESH_REQUIRED);
  }

  bool SameOriginContext(const Context& context) const {
    return context.workspace_id == initial_context_.workspace_id &&
           context.profile_token == initial_context_.profile_token &&
           context.window_token == initial_context_.window_token;
  }

  void Rebuild(Snapshot snapshot) {
    ClearPreview();
    if (!SameOriginContext(snapshot.context)) {
      Message(IDS_AHOI_TIDY_CONTEXT_CHANGED);
      return;
    }
    Result result = BuildProposal(snapshot, request_);
    if (!result.proposal) {
      Message(StatusMessage(result.status));
      return;
    }
    proposal_ = std::move(result.proposal);
    std::unordered_map<base::Uuid, std::u16string, base::UuidHash>
        parent_titles;
    for (const auto& node : snapshot.nodes) {
      if (!node.tombstone && node.type == tab_tree::TreeNodeType::kFolder) {
        parent_titles.emplace(node.id, node.title);
      }
    }
    size_t folder_index = 0;
    for (const Folder& folder : proposal_->folders()) {
      std::u16string parent = Text(IDS_AHOI_TIDY_WORKSPACE_ROOT);
      if (folder.parent_id) {
        parent = parent_titles.at(*folder.parent_id);
      }
      folder_labels_.push_back(base::StrCat({parent, u" › ", folder.title}));
      for (const Unit& unit : folder.units) {
        for (const Page& page : unit.pages) {
          rows_.push_back({.folder = folder_index,
                           .page = &page,
                           .split = unit.split_id.has_value()});
        }
      }
      ++folder_index;
    }
    if (table_observer_) {
      table_observer_->OnModelChanged();
    }
    Message(IDS_AHOI_TIDY_READY);
    SetButtonEnabled(ui::mojom::DialogButton::kOk, true);
  }

  void Refresh() {
    auto weak = weak_ptr_factory_.GetWeakPtr();
    auto capture = capture_;
    std::optional<Snapshot> current = capture.Run();
    if (!weak) {
      return;
    }
    if (!current) {
      ClearPreview();
      Message(IDS_AHOI_TIDY_OWNER_UNAVAILABLE);
      return;
    }
    Rebuild(std::move(*current));
  }

  bool Confirm() {
    if (committing_ || applied_ || !proposal_) {
      return false;
    }
    auto weak = weak_ptr_factory_.GetWeakPtr();
    auto capture = capture_;
    std::optional<Snapshot> current = capture.Run();
    if (!weak) {
      return false;
    }
    if (!current || !SameOriginContext(current->context) ||
        proposal_->Revalidate(*current) != Status::kOk) {
      ClearPreview();
      Message(current ? IDS_AHOI_TIDY_STALE
                      : IDS_AHOI_TIDY_OWNER_UNAVAILABLE);
      return false;
    }
    // The owner callback can synchronously delete this dialog through store
    // observers. Its immutable argument and callback must outlive that call.
    const Proposal accepted = *proposal_;
    auto commit = commit_;
    committing_ = true;
    SetButtonEnabled(ui::mojom::DialogButton::kOk, false);
    if (!weak) {
      return false;
    }
    const CommitOutcome outcome = commit.Run(accepted);
    if (!weak) {
      return false;
    }
    committing_ = false;
    if (outcome == CommitOutcome::kApplied) {
      applied_ = true;
      auto close = request_close_;
      close.Run();
      return false;
    }
    ClearPreview();
    Message(outcome == CommitOutcome::kStale
                ? IDS_AHOI_TIDY_STALE
                : outcome == CommitOutcome::kOwnerUnavailable
                      ? IDS_AHOI_TIDY_OWNER_UNAVAILABLE
                      : IDS_AHOI_TIDY_FAILED);
    return false;
  }

  Context initial_context_;
  Request request_;
  CaptureCallback capture_;
  CommitCallback commit_;
  base::RepeatingClosure request_close_;
  std::optional<Proposal> proposal_;
  std::vector<Row> rows_;
  std::vector<std::u16string> folder_labels_;
  raw_ptr<ui::TableModelObserver> table_observer_ = nullptr;
  raw_ptr<views::TableView> table_ = nullptr;
  raw_ptr<views::Combobox> rule_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<views::Label> status_ = nullptr;
  raw_ptr<views::MdTextButton> refresh_ = nullptr;
  bool committing_ = false;
  bool applied_ = false;
  base::ScopedObservation<views::View, views::ViewObserver>
      contents_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      viewport_observation_{this};
  base::WeakPtrFactory<TabOrganizationDialog> weak_ptr_factory_{this};
};

}  // namespace

std::unique_ptr<views::BubbleDialogDelegate> CreateTabOrganizationDialog(
    views::View* anchor,
    Snapshot initial_snapshot,
    Request request,
    CaptureCallback capture,
    CommitCallback commit,
    base::RepeatingClosure request_close) {
  if (!anchor || !capture || !commit || !request_close) {
    return nullptr;
  }
  return std::make_unique<TabOrganizationDialog>(
      anchor, std::move(initial_snapshot), std::move(request),
      std::move(capture), std::move(commit), std::move(request_close));
}

}  // namespace ahoi::tab_organization

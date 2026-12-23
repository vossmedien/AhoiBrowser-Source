// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/live_preview/preview_viewer.h"
#include "ahoi/browser/live_preview/source_session.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::live_preview {
namespace {

// Two ends of one connection in the same process, delivered asynchronously.
class PipeLink final : public Link {
 public:
  static std::pair<std::unique_ptr<PipeLink>, std::unique_ptr<PipeLink>>
  Create() {
    auto a = std::make_unique<PipeLink>();
    auto b = std::make_unique<PipeLink>();
    a->other_ = b->weak_factory_.GetWeakPtr();
    b->other_ = a->weak_factory_.GetWeakPtr();
    return {std::move(a), std::move(b)};
  }
  ~PipeLink() override {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PipeLink::Close, other_));
  }

  void Start(MessageCallback on_message, base::OnceClosure on_closed) override {
    on_message_ = std::move(on_message);
    on_closed_ = std::move(on_closed);
  }
  void Send(std::vector<uint8_t> message) override {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&PipeLink::Receive, other_, std::move(message)));
  }

 private:
  void Receive(std::vector<uint8_t> bytes) {
    ASSERT_TRUE(reader_.Append(bytes));
    while (std::optional<Message> message = reader_.Next()) {
      base::WeakPtr<PipeLink> self = weak_factory_.GetWeakPtr();
      on_message_.Run(std::move(*message));
      if (!self) {
        return;
      }
    }
  }
  void Close() {
    if (on_closed_) {
      std::move(on_closed_).Run();
    }
  }

  base::WeakPtr<PipeLink> other_;
  MessageReader reader_;
  MessageCallback on_message_;
  base::OnceClosure on_closed_;
  base::WeakPtrFactory<PipeLink> weak_factory_{this};
};

class Counted : public Holder {
 public:
  explicit Counted(int* count) : count_(count) { ++*count_; }
  ~Counted() override { --*count_; }

 private:
  raw_ptr<int> count_;
};

class FakeHost final : public SourceHost {
 public:
  class Feed final : public PictureFeed {
   public:
    explicit Feed(FakeHost* host) : host_(host) { ++host_->feeds; }
    ~Feed() override { --host_->feeds; }
    void OnPictureShown() override { ++host_->shown; }

   private:
    raw_ptr<FakeHost> host_;
  };

  std::optional<std::u16string> OwnDeviceName(const base::Uuid& id) override {
    return id == viewer ? std::make_optional(std::u16string(u"MacBook"))
                        : std::nullopt;
  }
  std::optional<std::string> LocalDocument(const base::Uuid& id) override {
    return id == page ? std::make_optional(document) : std::nullopt;
  }
  bool MayAsk() override { return may_ask; }
  void OnDeclined() override { ++declined; }
  bool IsRefusing() override { return refusing; }
  bool IsScreenLocked() override { return locked; }
  std::unique_ptr<Holder> Ask(
      const base::Uuid&,
      const std::u16string&,
      base::OnceCallback<void(bool)> callback) override {
    answer = std::move(callback);
    return std::make_unique<Counted>(&questions);
  }
  std::unique_ptr<Holder> ShowNotice(const base::Uuid&,
                                     const std::u16string&,
                                     base::OnceClosure callback) override {
    stop = std::move(callback);
    return std::make_unique<Counted>(&notices);
  }
  std::unique_ptr<PictureFeed> Capture(const base::Uuid&,
                                       PictureCallback on_picture,
                                       base::OnceClosure on_ended) override {
    picture = std::move(on_picture);
    ended = std::move(on_ended);
    return std::make_unique<Feed>(this);
  }

  base::Uuid page = base::Uuid::GenerateRandomV4();
  base::Uuid viewer = base::Uuid::GenerateRandomV4();
  std::string document = "file:///a.html";
  bool may_ask = true;
  bool refusing = false;
  int declined = 0;
  bool locked = false;
  int questions = 0;
  int notices = 0;
  int feeds = 0;
  int shown = 0;
  base::OnceCallback<void(bool)> answer;
  base::OnceClosure stop;
  PictureCallback picture;
  base::OnceClosure ended;
};

class PreviewRolesTest : public testing::Test {
 protected:
  void Ask(const base::Uuid& page, const base::Uuid& viewer_device) {
    auto [viewer_end, source_end] = PipeLink::Create();
    source_ = std::make_unique<SourceSession>(
        std::move(source_end), host_,
        base::BindOnce([](std::unique_ptr<SourceSession>* owner,
                          SourceSession*) { owner->reset(); },
                       &source_));
    source_->Start();
    viewer_ = std::make_unique<PreviewViewer>(
        LinkKey(), base::Uuid::GenerateRandomV4(),
        Request{.page_id = page, .viewer_device_id = viewer_device},
        base::BindRepeating(
            [](std::unique_ptr<Link>* link,
               base::RepeatingCallback<bool(std::string_view)>,
               base::OnceCallback<void(std::unique_ptr<Link>)> found) {
              if (*link) {
                std::move(found).Run(std::move(*link));
              }
              return std::make_unique<LinkSearch>();
            },
            base::Owned(std::make_unique<std::unique_ptr<Link>>(
                std::move(viewer_end)))),
        base::BindRepeating([](std::vector<ViewerState>* states,
                               ViewerState state) { states->push_back(state); },
                            &states_),
        base::BindRepeating(
            [](std::vector<std::vector<uint8_t>>* pictures,
               std::vector<uint8_t> jpeg) {
              pictures->push_back(std::move(jpeg));
            },
            &pictures_));
    viewer_->Start();
    Settle();
  }
  void Settle() { environment_.RunUntilIdle(); }
  void Allow() {
    std::move(host_.answer).Run(true);
    Settle();
  }

  base::test::TaskEnvironment environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  FakeHost host_;
  std::unique_ptr<SourceSession> source_;
  std::unique_ptr<PreviewViewer> viewer_;
  std::vector<ViewerState> states_;
  std::vector<std::vector<uint8_t>> pictures_;
};

TEST_F(PreviewRolesTest, ShowsPicturesOnlyAfterApprovalAndOneAtATime) {
  Ask(host_.page, host_.viewer);
  EXPECT_EQ(ViewerState::kAsking, viewer_->state());
  EXPECT_EQ(1, host_.questions);
  EXPECT_EQ(0, host_.feeds);

  Allow();
  EXPECT_EQ(ViewerState::kLive, viewer_->state());
  EXPECT_EQ(0, host_.questions);
  EXPECT_EQ(1, host_.notices);

  host_.picture.Run({1, 2, 3});
  host_.picture.Run({4});  // The first one is not on the screen yet.
  Settle();
  ASSERT_EQ(1u, pictures_.size());
  EXPECT_EQ((std::vector<uint8_t>{1, 2, 3}), pictures_[0]);
  viewer_->OnPictureShown();
  Settle();
  EXPECT_EQ(1, host_.shown);
  host_.picture.Run({5});
  Settle();
  EXPECT_EQ(2u, pictures_.size());
}

TEST_F(PreviewRolesTest, DeclinedAndUnansweredRequestsShowNothing) {
  Ask(host_.page, host_.viewer);
  std::move(host_.answer).Run(false);
  Settle();
  EXPECT_EQ(ViewerState::kDenied, viewer_->state());
  EXPECT_EQ(0, host_.feeds);
  EXPECT_EQ(1, host_.declined);

  Ask(host_.page, host_.viewer);
  environment_.FastForwardBy(base::Minutes(2));
  EXPECT_EQ(ViewerState::kDenied, viewer_->state());
  EXPECT_EQ(0, host_.questions);
  EXPECT_EQ(2, host_.declined);

  // The next requests are refused without a question.
  host_.refusing = true;
  Ask(host_.page, host_.viewer);
  EXPECT_EQ(ViewerState::kDenied, viewer_->state());
  EXPECT_EQ(0, host_.questions);
  EXPECT_EQ(2, host_.declined);
}

TEST_F(PreviewRolesTest, UnknownDeviceIsNotEvenAsked) {
  Ask(host_.page, base::Uuid::GenerateRandomV4());
  EXPECT_EQ(0, host_.questions);
  EXPECT_FALSE(source_);
  EXPECT_EQ(ViewerState::kUnreachable, viewer_->state());
}

TEST_F(PreviewRolesTest, OtherPagesBusyAndLockedMacsAreNotAsked) {
  Ask(base::Uuid::GenerateRandomV4(), host_.viewer);
  EXPECT_EQ(ViewerState::kPageGone, viewer_->state());
  host_.may_ask = false;
  Ask(host_.page, host_.viewer);
  EXPECT_EQ(ViewerState::kBusy, viewer_->state());
  host_.may_ask = true;
  host_.locked = true;
  Ask(host_.page, host_.viewer);
  EXPECT_EQ(ViewerState::kDenied, viewer_->state());
  EXPECT_EQ(0, host_.questions);
}

TEST_F(PreviewRolesTest, PageChangedWhileAskedIsNotShown) {
  Ask(host_.page, host_.viewer);
  host_.page = base::Uuid::GenerateRandomV4();
  Allow();
  EXPECT_EQ(ViewerState::kPageGone, viewer_->state());
  EXPECT_EQ(0, host_.feeds);
}

TEST_F(PreviewRolesTest, ApprovalCoversOnlyTheFileInQuestion) {
  Ask(host_.page, host_.viewer);
  host_.document = "file:///b.html";
  Allow();
  EXPECT_EQ(ViewerState::kPageGone, viewer_->state());
  EXPECT_EQ(0, host_.feeds);

  Ask(host_.page, host_.viewer);
  Allow();
  pictures_.clear();
  host_.document = "file:///c.html";
  host_.picture.Run({1});
  Settle();
  EXPECT_TRUE(pictures_.empty());
  EXPECT_EQ(ViewerState::kPageGone, viewer_->state());
}

TEST_F(PreviewRolesTest, EverySideCanEndIt) {
  // The bar in the shown tab.
  Ask(host_.page, host_.viewer);
  Allow();
  std::move(host_.stop).Run();
  Settle();
  EXPECT_EQ(ViewerState::kStopped, viewer_->state());
  EXPECT_EQ(0, host_.feeds + host_.notices);

  // The tab goes elsewhere.
  Ask(host_.page, host_.viewer);
  Allow();
  std::move(host_.ended).Run();
  Settle();
  EXPECT_EQ(ViewerState::kPageGone, viewer_->state());

  // The preview page is closed.
  Ask(host_.page, host_.viewer);
  Allow();
  viewer_.reset();
  Settle();
  EXPECT_FALSE(source_);
  EXPECT_EQ(0, host_.feeds + host_.notices);

  // The Mac is locked, without any new picture.
  Ask(host_.page, host_.viewer);
  Allow();
  host_.locked = true;
  environment_.FastForwardBy(base::Seconds(1));
  EXPECT_EQ(ViewerState::kStopped, viewer_->state());
  EXPECT_EQ(0, host_.feeds + host_.notices);
  host_.locked = false;

  // The access of the other device is revoked before the next picture.
  Ask(host_.page, host_.viewer);
  Allow();
  pictures_.clear();
  host_.viewer = base::Uuid::GenerateRandomV4();
  host_.picture.Run({1});
  Settle();
  EXPECT_TRUE(pictures_.empty());
  EXPECT_EQ(ViewerState::kStopped, viewer_->state());
}

TEST_F(PreviewRolesTest, SilentMacIsReportedUnreachable) {
  Ask(host_.page, host_.viewer);
  viewer_.reset();
  viewer_ = std::make_unique<PreviewViewer>(
      LinkKey(), base::Uuid::GenerateRandomV4(),
      Request{.page_id = host_.page, .viewer_device_id = host_.viewer},
      base::BindRepeating([](base::RepeatingCallback<bool(std::string_view)>,
                             base::OnceCallback<void(std::unique_ptr<Link>)>) {
        return std::make_unique<LinkSearch>();
      }),
      base::DoNothing(), base::DoNothing());
  viewer_->Start();
  environment_.FastForwardBy(base::Seconds(11));
  EXPECT_EQ(ViewerState::kSearching, viewer_->state());
  environment_.FastForwardBy(base::Seconds(1));
  EXPECT_EQ(ViewerState::kUnreachable, viewer_->state());
}

}  // namespace
}  // namespace ahoi::live_preview

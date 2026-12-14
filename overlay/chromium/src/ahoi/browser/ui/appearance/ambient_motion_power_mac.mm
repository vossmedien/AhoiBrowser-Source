// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import <Foundation/Foundation.h>

#include <utility>

#import "ahoi/browser/ui/appearance/ambient_motion_policy.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"

namespace ahoi::appearance {

struct LowPowerModeObserver::Impl {
  explicit Impl(base::RepeatingClosure changed_callback)
      : changed(std::move(changed_callback)) {}

  ~Impl() {
    if (observer) {
      [NSNotificationCenter.defaultCenter removeObserver:observer];
    }
  }

  void Notify() { changed.Run(); }

  base::RepeatingClosure changed;
  id observer = nil;
  base::WeakPtrFactory<Impl> weak_factory{this};
};

bool IsLowPowerModeEnabled() {
  return NSProcessInfo.processInfo.lowPowerModeEnabled ||
         base::CommandLine::ForCurrentProcess()->HasSwitch(
             kForceLowPowerModeSwitch);
}

LowPowerModeObserver::LowPowerModeObserver(base::RepeatingClosure changed)
    : impl_(std::make_unique<Impl>(std::move(changed))) {
  // Foundation posts this notification on an arbitrary thread. Hop back to
  // the owning sequence; the weak pointer drops a notification that arrives
  // after the owner is gone.
  scoped_refptr<base::SequencedTaskRunner> task_runner =
      base::SequencedTaskRunner::GetCurrentDefault();
  base::WeakPtr<Impl> weak_impl = impl_->weak_factory.GetWeakPtr();
  impl_->observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSProcessInfoPowerStateDidChangeNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification* notification) {
                task_runner->PostTask(
                    FROM_HERE, base::BindOnce(&Impl::Notify, weak_impl));
              }];
}

LowPowerModeObserver::~LowPowerModeObserver() = default;

}  // namespace ahoi::appearance

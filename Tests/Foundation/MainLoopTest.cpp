// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/MainLoop.h"

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

namespace veyrune::foundation {
namespace {

using namespace std::chrono_literals;

TEST(MainLoop, RunsWorkPostedByAnotherThreadOnItsOwn) {
  MainLoop loop;
  std::thread::id ran;
  std::thread worker([&] {
    loop.post([&] {
      ran = std::this_thread::get_id();
      loop.quit();
    });
  });
  loop.run();
  worker.join();
  EXPECT_EQ(ran, std::this_thread::get_id());
}

TEST(MainLoop, RunsADelayedCallbackOnce) {
  MainLoop loop;
  int calls = 0;
  const Source once = loop.after(1ms, [&] { ++calls; });
  const Source stop = loop.after(50ms, [&] { loop.quit(); });
  loop.run();
  EXPECT_EQ(calls, 1);
}

TEST(MainLoop, DestroyingTheSourceCancelsItsCallback) {
  MainLoop loop;
  int calls = 0;
  {
    const Source cancelled = loop.after(0ms, [&] { ++calls; });
  }
  const Source stop = loop.after(10ms, [&] { loop.quit(); });
  loop.run();
  EXPECT_EQ(calls, 0);
}

TEST(MainLoop, ACallbackMayDestroyItsOwnSource) {
  MainLoop loop;
  Source timer;
  timer = loop.after(0ms, [&] {
    timer.reset();
    loop.quit();
  });
  loop.run();
  EXPECT_EQ(timer, nullptr);
}

TEST(MainLoop, TreatsANegativeDelayAsNone) {
  MainLoop loop;
  const Source now = loop.after(-1ms, [&] { loop.quit(); });
  loop.run();
}

}  // namespace
}  // namespace veyrune::foundation

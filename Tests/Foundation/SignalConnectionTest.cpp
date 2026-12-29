// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/SignalConnection.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <utility>

namespace veyrune::foundation {
namespace {

void count(GSimpleAction*, GVariant*, gpointer calls) { ++*static_cast<int*>(calls); }

GObjectPtr<GSimpleAction> newAction() {
  return GObjectPtr<GSimpleAction>(g_simple_action_new("test", nullptr));
}

void activate(GSimpleAction* action) { g_action_activate(G_ACTION(action), nullptr); }

SignalConnection connect(GSimpleAction* action, int& calls) {
  return SignalConnection(action, "activate", G_CALLBACK(count), &calls);
}

TEST(SignalConnection, DisconnectsWhenDestroyed) {
  const auto action = newAction();
  int calls = 0;
  {
    const SignalConnection connection = connect(action.get(), calls);
    activate(action.get());
  }
  activate(action.get());
  EXPECT_EQ(calls, 1);
}

TEST(SignalConnection, KeepsTheEmitterAliveUntilDestroyed) {
  auto action = newAction();
  gpointer alive = action.get();
  g_object_add_weak_pointer(G_OBJECT(action.get()), &alive);
  int calls = 0;
  {
    const SignalConnection connection = connect(action.get(), calls);
    action.reset();
    EXPECT_NE(alive, nullptr);
  }
  EXPECT_EQ(alive, nullptr);
}

TEST(SignalConnection, MovingKeepsOneHandlerAndDisconnectsTheReplacedOne) {
  const auto kept = newAction();
  const auto replaced = newAction();
  int keptCalls = 0;
  int replacedCalls = 0;
  SignalConnection connection = connect(replaced.get(), replacedCalls);
  {
    SignalConnection source = connect(kept.get(), keptCalls);
    connection = std::move(source);
  }
  activate(kept.get());
  activate(replaced.get());
  EXPECT_EQ(keptCalls, 1);
  EXPECT_EQ(replacedCalls, 0);

  const SignalConnection moved(std::move(connection));
  activate(kept.get());
  EXPECT_EQ(keptCalls, 2);
}

TEST(SignalConnection, ToleratesAnEmitterThatWasDisposed) {
  const auto action = newAction();
  int calls = 0;
  const SignalConnection connection = connect(action.get(), calls);
  g_object_run_dispose(G_OBJECT(action.get()));
}

}  // namespace
}  // namespace veyrune::foundation

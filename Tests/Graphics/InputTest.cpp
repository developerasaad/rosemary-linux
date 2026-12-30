// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Input.h"

#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdlib>
#include <string>

#include "Graphics/Keyboard.h"

namespace veyrune::graphics {
namespace {

TEST(TouchTracker, KeepsEachPointOnItsSurface) {
  TouchTracker<int> tracker;
  int first = 0;
  int second = 0;
  tracker.down(1, &first, {1, 1});
  tracker.down(2, &second, {2, 2});
  const auto moved = tracker.move(1, {5, 5});
  ASSERT_TRUE(moved);
  EXPECT_EQ(moved->target, &first);
  const auto lifted = tracker.lift(2);
  ASSERT_TRUE(lifted);
  EXPECT_EQ(lifted->target, &second);
  EXPECT_EQ(lifted->position, SkPoint::Make(2, 2));
  EXPECT_FALSE(tracker.move(2, {0, 0}));
  EXPECT_FALSE(tracker.lift(7));
}

TEST(TouchTracker, DropsThePointsOfADestroyedSurface) {
  TouchTracker<int> tracker;
  int first = 0;
  int second = 0;
  tracker.down(1, &first, {1, 1});
  tracker.down(2, &second, {2, 2});
  tracker.forget(&first);
  EXPECT_FALSE(tracker.move(1, {3, 3}));
  const auto cancelled = tracker.takeAny();
  ASSERT_TRUE(cancelled);
  EXPECT_EQ(cancelled->id, 2);
  EXPECT_FALSE(tracker.takeAny());
}

TEST(TextInputUpdate, CollectsTheChangesOfOneDone) {
  TextInputUpdate update;
  update.preedit("w");
  update.deleteSurrounding(2, 1);
  update.commit("new");
  const TextInputEvent event = update.take();
  EXPECT_EQ(event.deleteBefore, 2U);
  EXPECT_EQ(event.deleteAfter, 1U);
  EXPECT_EQ(event.commit, "new");
  EXPECT_EQ(event.preedit, "w");
  // Nothing carries over, so a done without a preedit clears it.
  const TextInputEvent next = update.take();
  EXPECT_EQ(next.deleteBefore, 0U);
  EXPECT_TRUE(next.commit.empty());
  EXPECT_TRUE(next.preedit.empty());
}

// The default keymap of the system, in the format wl_keyboard sends it.
std::string defaultKeymap() {
  xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
  std::string text;
  if (keymap) {
    char* serialized = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    text = serialized;
    std::free(serialized);
    xkb_keymap_unref(keymap);
  }
  xkb_context_unref(context);
  return text;
}

// evdev key codes.
constexpr std::uint32_t kKeyA = 30;
constexpr std::uint32_t kKeyEnter = 28;
constexpr std::uint32_t kKeyLeftShift = 42;

TEST(Keyboard, TranslatesKeysWithTheCompositorsKeymap) {
  Keyboard keyboard;
  EXPECT_FALSE(keyboard.translate(kKeyA, true));
  EXPECT_FALSE(keyboard.setKeymap("not a keymap"));
  ASSERT_TRUE(keyboard.setKeymap(defaultKeymap()));

  const auto plain = keyboard.translate(kKeyA, true);
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->text, "a");
  EXPECT_EQ(plain->keysym, static_cast<std::uint32_t>(XKB_KEY_a));
  EXPECT_FALSE(plain->shift);
  EXPECT_EQ(keyboard.translate(kKeyA, false)->text, "");
  // Holding a letter repeats it; holding a modifier does not.
  EXPECT_TRUE(keyboard.repeats(kKeyA));
  EXPECT_FALSE(keyboard.repeats(kKeyLeftShift));

  // Return is a key, not text.
  const auto enter = keyboard.translate(kKeyEnter, true);
  EXPECT_EQ(enter->keysym, static_cast<std::uint32_t>(XKB_KEY_Return));
  EXPECT_EQ(enter->text, "");

  xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
  xkb_state* state = xkb_state_new(keymap);
  xkb_state_update_key(state, kKeyLeftShift + 8, XKB_KEY_DOWN);
  keyboard.setModifiers(xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED), 0, 0, 0);
  const auto shifted = keyboard.translate(kKeyA, true);
  EXPECT_EQ(shifted->text, "A");
  EXPECT_TRUE(shifted->shift);
  xkb_state_unref(state);
  xkb_keymap_unref(keymap);
  xkb_context_unref(context);
}

}  // namespace
}  // namespace veyrune::graphics

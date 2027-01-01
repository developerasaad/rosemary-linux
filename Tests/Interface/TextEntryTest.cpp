// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Text fields and the on-screen keyboard.
#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Harness.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/NameEditor.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::toolkit {
namespace {

class TextEntry : public SceneTest {
 protected:
  TextField& showField(TextFieldKind kind) {
    auto root = std::make_unique<Overlay>(Insets::all(20));
    TextField& field = root->emplace<TextField>("Password", kind);
    field.setAlign(Align::Stretch, Align::Start);
    show(std::move(root));
    return field;
  }

  void press(std::uint32_t keysym, const std::string& text = {}) {
    scene->key({.keysym = keysym, .text = text, .pressed = true});
  }

  Keyboard& showKeyboard() {
    return show(
        std::make_unique<Keyboard>([this](const KeyEvent& event) { typed.push_back(event); }),
        {kWidth, static_cast<int>(Keyboard::height(Metrics{}.keyHeight))});
  }

  // Taps the key with this accessible name.
  void key(const std::string& name) {
    for (const SemanticNode& node : scene->semantics()) {
      if (node.semantics.role == Role::Key && node.semantics.label == name) {
        tap(node.bounds.centerX(), node.bounds.centerY());
        return;
      }
    }
    ADD_FAILURE() << "no key " << name;
  }

  std::string text() const {
    std::string result;
    for (const KeyEvent& event : typed) {
      result += event.text;
    }
    return result;
  }

  std::vector<KeyEvent> typed;
};

TEST_F(TextEntry, AsksForTextInputWhileFocused) {
  TextField& field = showField(TextFieldKind::Plain);
  EXPECT_FALSE(output.textInput);
  tap(field);
  ASSERT_EQ(scene->focused(), &field);
  ASSERT_TRUE(output.textInput);
  EXPECT_FALSE(output.textInput->password);
  EXPECT_EQ(output.textInput->cursorRect.y(), 20);
  press(0, "a");
  press(0, "b");
  EXPECT_EQ(output.textInput->surrounding, "ab");
  EXPECT_EQ(output.textInput->cursor, 2);
  scene->focus(nullptr);
  EXPECT_FALSE(output.textInput);
}

TEST_F(TextEntry, MovesTheFocusWithTabAndMarksItOnlyThen) {
  auto root = std::make_unique<Overlay>(Insets::all(20));
  auto& column = root->emplace<Linear>(Axis::Vertical, 12.0F);
  TextField& first = column.emplace<TextField>("First", TextFieldKind::Plain);
  TextField& second = column.emplace<TextField>("Second", TextFieldKind::Plain);
  show(std::move(root));
  tap(first);
  EXPECT_FALSE(scene->focusVisible());
  press(XKB_KEY_Tab);
  EXPECT_EQ(scene->focused(), &second);
  EXPECT_TRUE(scene->focusVisible());
  press(XKB_KEY_Tab);
  EXPECT_EQ(scene->focused(), &first);
  press(XKB_KEY_ISO_Left_Tab);
  EXPECT_EQ(scene->focused(), &second);
  EXPECT_TRUE(second.text().empty());
  tap(second);
  EXPECT_FALSE(scene->focusVisible());
}

TEST_F(TextEntry, DropsTheFocusOfARemovedField) {
  TextField& field = showField(TextFieldKind::Plain);
  tap(field);
  field.parent()->remove(field);
  EXPECT_EQ(scene->focused(), nullptr);
  EXPECT_FALSE(output.textInput);
}

TEST_F(TextEntry, EditsWholeCharacters) {
  TextField& field = showField(TextFieldKind::Plain);
  tap(field);
  int submitted = 0;
  field.setOnSubmit([&] { ++submitted; });
  press(0, "a");
  press(0, "\xc3\xa9");  // é
  press(0, "c");
  press(XKB_KEY_Left);
  press(XKB_KEY_BackSpace);
  EXPECT_EQ(field.text(), "ac");
  press(XKB_KEY_Delete);
  EXPECT_EQ(field.text(), "a");
  press(XKB_KEY_Home);
  press(0, "x");
  press(XKB_KEY_End);
  press(XKB_KEY_Return);
  EXPECT_EQ(field.text(), "xa");
  EXPECT_EQ(submitted, 1);
}

TEST_F(TextEntry, AppliesTheChangesOfAnInputMethod) {
  TextField& field = showField(TextFieldKind::Plain);
  tap(field);
  std::string reported;
  field.setOnChange([&](const std::string& value) { reported = value; });
  scene->textInput({.commit = "n\xc3\xa9"});
  scene->textInput({.preedit = "w"});
  EXPECT_EQ(field.text(), "n\xc3\xa9");
  // One byte before the cursor takes the whole character.
  scene->textInput({.deleteBefore = 1, .commit = "ew"});
  EXPECT_EQ(field.text(), "new");
  EXPECT_EQ(reported, "new");
}

TEST_F(TextEntry, KeepsAPasswordToItself) {
  TextField& field = showField(TextFieldKind::Password);
  tap(field);
  scene->textInput({.commit = "secret"});
  EXPECT_EQ(field.text(), "secret");
  ASSERT_TRUE(output.textInput);
  EXPECT_TRUE(output.textInput->password);
  EXPECT_TRUE(output.textInput->surrounding.empty());
  EXPECT_TRUE(field.semantics().value.empty());
  field.setSystemKeyboard(false);
  EXPECT_FALSE(output.textInput);
}

TEST_F(TextEntry, WipesAClearedPassword) {
  TextField& field = showField(TextFieldKind::Password);
  tap(field);
  press(0, "s");
  press(0, "e");
  press(0, "c");
  // One buffer for the field's life; reading past the size looks at what is left.
  const char* const buffer = field.text().data();
  press(XKB_KEY_BackSpace);
  field.clear();
  EXPECT_EQ(field.text().data(), buffer);
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(buffer[i], '\0') << i;
  }
}

TEST_F(TextEntry, TypesEveryPrintableAsciiCharacter) {
  Keyboard& keyboard = showKeyboard();
  std::set<std::string> labels;
  const auto collect = [&] {
    for (const Keyboard::Key& entry : keyboard.keys()) {
      if (entry.action == Keyboard::Action::Type) {
        labels.insert(entry.label);
      }
    }
  };
  collect();
  key("?123");
  collect();
  for (char c = '!'; c <= '~'; ++c) {
    const bool upper = c >= 'A' && c <= 'Z';
    const std::string label(1, upper ? static_cast<char>(c - 'A' + 'a') : c);
    EXPECT_TRUE(labels.count(label)) << "no key types " << c;
  }
}

TEST_F(TextEntry, TypesWithShiftAndTheSymbolPages) {
  Keyboard& keyboard = showKeyboard();
  key("Shift");
  key("A");
  key("b");
  key("Shift");
  key("Shift");
  key("C");
  key("D");
  EXPECT_EQ(keyboard.latch(Keyboard::Modifier::Shift), Keyboard::Latch::Locked);
  key("Shift");
  key("Space");
  key("?123");
  key("1");
  key("_");
  key("ABC");
  key("Return");
  key("Backspace");
  EXPECT_EQ(text(), "AbCD 1_");
  // Keys that type no text are pressed and released.
  ASSERT_GE(typed.size(), 4U);
  const auto& enter = typed[typed.size() - 4];
  EXPECT_EQ(enter.keysym, static_cast<std::uint32_t>(XKB_KEY_Return));
  EXPECT_TRUE(enter.pressed);
  EXPECT_FALSE(typed[typed.size() - 3].pressed);
  EXPECT_EQ(typed[typed.size() - 2].keysym, static_cast<std::uint32_t>(XKB_KEY_BackSpace));
  EXPECT_FALSE(typed.back().pressed);
}

TEST_F(TextEntry, LocksShiftOnlyOnADoubleTap) {
  Keyboard& keyboard = showKeyboard();
  key("Shift");
  clock += std::chrono::milliseconds(400);
  key("Shift");
  EXPECT_EQ(keyboard.latch(Keyboard::Modifier::Shift), Keyboard::Latch::Off);
}

TEST_F(TextEntry, KeepsTheOrderOfTwoFingers) {
  showKeyboard();
  const float y = 6 + 44 + 22;  // the middle of the letters' first row
  touch(TouchPhase::Down, 10, y, 1);
  touch(TouchPhase::Down, 55, y, 2);
  touch(TouchPhase::Up, 55, y, 2);
  touch(TouchPhase::Up, 10, y, 1);
  EXPECT_EQ(text(), "qw");
}

TEST_F(TextEntry, RepeatsAHeldBackspace) {
  showKeyboard();
  const float y = 6 + 3 * 44 + 22;  // the row of Backspace
  touch(TouchPhase::Down, kWidth - 10, y);
  EXPECT_EQ(typed.size(), 1U);
  runFor(std::chrono::milliseconds(650));
  touch(TouchPhase::Up, kWidth - 10, y);
  const std::size_t count = typed.size();
  ASSERT_GE(count, 3U);
  EXPECT_TRUE(typed[count - 2].repeated);
  EXPECT_FALSE(typed.back().pressed);
  runFor(std::chrono::milliseconds(200));
  EXPECT_EQ(typed.size(), count);
}

TEST_F(TextEntry, AppliesLatchedModifiersToTheNextKeyOnly) {
  Keyboard& keyboard =
      show(std::make_unique<Keyboard>([this](const KeyEvent& event) { typed.push_back(event); },
                                      Keyboard::Options{.shortcuts = true}),
           {kWidth, static_cast<int>(Keyboard::height(Metrics{}.keyHeight, {.shortcuts = true}))});
  key("Ctrl");
  EXPECT_EQ(keyboard.latch(Keyboard::Modifier::Control), Keyboard::Latch::Once);
  key("c");
  ASSERT_EQ(typed.size(), 2U);
  EXPECT_EQ(typed[0].keysym, static_cast<std::uint32_t>(XKB_KEY_c));
  EXPECT_TRUE(typed[0].control);
  EXPECT_TRUE(typed[0].text.empty());
  EXPECT_FALSE(typed[1].pressed);
  EXPECT_EQ(keyboard.latch(Keyboard::Modifier::Control), Keyboard::Latch::Off);
  key("c");
  EXPECT_EQ(typed.back().text, "c");
}

TEST_F(TextEntry, ReleasesWhatIsHeldWhenItIsReset) {
  Keyboard& keyboard = showKeyboard();
  const float y = 6 + 3 * 44 + 22;  // the row of Backspace
  touch(TouchPhase::Down, kWidth - 10, y);
  keyboard.reset();
  ASSERT_EQ(typed.size(), 2U);
  EXPECT_FALSE(typed.back().pressed);
  runFor(std::chrono::milliseconds(600));
  EXPECT_EQ(typed.size(), 2U);
}

TEST_F(TextEntry, NamesInPlaceAndTakesOnlyAChangedNameThatCanBeGiven) {
  auto root = std::make_unique<Overlay>();
  NameEditor& editor = root->emplace<NameEditor>();
  show(std::move(root));
  std::vector<std::string> committed;
  int ended = 0;
  const auto edit = [&] {
    editor.edit({.initial = "photo.jpg",
                 .selected = 5,
                 .problem =
                     [](const std::string& name) {
                       return name.find('/') == std::string::npos ? std::string()
                                                                  : std::string("no");
                     },
                 .commit = [&committed](const std::string& name) { committed.push_back(name); },
                 .ended = [&ended] { ++ended; },
                 .anchor = [] { return std::optional(SkRect::MakeXYWH(20, 200, 200, 24)); }});
    scene->layout();
  };

  // The selected stem is replaced as it is typed; Return takes the name.
  edit();
  press(0, "cat");
  press(XKB_KEY_Return);
  EXPECT_EQ(committed, std::vector<std::string>{"cat.jpg"});
  EXPECT_FALSE(editor.editing());

  edit();
  press(0, "dog");
  press(XKB_KEY_Escape);
  EXPECT_EQ(committed.size(), 1U);
  EXPECT_FALSE(editor.editing());

  // A name that cannot be given keeps the editing, until a tap elsewhere gives
  // it up.
  edit();
  press(0, "a/b");
  press(XKB_KEY_Return);
  EXPECT_TRUE(editor.editing());
  tap(10, 600);
  EXPECT_FALSE(editor.editing());

  // Unchanged, nothing is renamed.
  edit();
  tap(10, 600);
  EXPECT_FALSE(editor.editing());
  EXPECT_EQ(committed.size(), 1U);
  EXPECT_EQ(ended, 4);
}

}  // namespace
}  // namespace veyrune::toolkit

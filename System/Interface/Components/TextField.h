// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <functional>
#include <string>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

enum class TextFieldKind { Plain, Password };

// One line of text. It takes keys, from a keyboard or an on-screen one, and the
// changes of an input method. While focused it asks the system for text input,
// which raises the system's on-screen keyboard. A password keeps its text in one
// buffer, which is wiped when the text is replaced or the field destroyed.
class TextField : public View {
 public:
  static constexpr std::size_t kMaxBytes = 512;

  explicit TextField(std::string placeholder, TextFieldKind kind = TextFieldKind::Plain);
  ~TextField() override;

  const std::string& text() const { return text_; }
  // The cursor, in bytes of text().
  std::size_t cursor() const { return cursor_; }
  void setText(std::string text);
  void clear() { setText({}); }
  void setPlaceholder(std::string placeholder);
  // Shown in place of the placeholder, in the error colour, until something is
  // typed; empty to show the placeholder again.
  void setError(std::string error);
  // A short shake, as for a rejected password.
  void shake();
  // Typing changes nothing; setText() still does.
  void setReadOnly(bool readOnly) { readOnly_ = readOnly; }
  void setOnChange(std::function<void(const std::string&)> callback) {
    changed_ = std::move(callback);
  }
  // Return was pressed. The callback may destroy the field.
  void setOnSubmit(std::function<void()> callback) { submitted_ = std::move(callback); }
  // False where the surface draws its own keyboard, as the lock screen does.
  void setSystemKeyboard(bool wanted);
  void focus();

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  bool handleKey(const KeyEvent& event) override;
  void handleTextInput(const TextInputEvent& event) override;
  std::optional<TextInputState> textInput() const override;
  void focusChanged() override;
  bool onFrame(Time now) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  void wipe();
  void insert(const std::string& text);
  void erase(std::size_t from, std::size_t to);
  // The start of the character before or after a position.
  std::size_t previous(std::size_t position) const;
  std::size_t next(std::size_t position) const;
  // The text as shown, and where the cursor and preedit end in it.
  std::string shown(std::size_t& caret) const;
  // Lays out the shown text; returns the caret's position within the field.
  float caretPosition(const Appearance& appearance) const;
  void changed();
  void moved();

  std::string placeholder_;
  std::string error_;
  Animator shake_{0, 0.002F};
  TextFieldKind kind_;
  std::string text_;
  std::string preedit_;
  std::size_t cursor_ = 0;
  bool systemKeyboard_ = true;
  bool readOnly_ = false;
  TapRecognizer tap_;
  std::function<void(const std::string&)> changed_;
  std::function<void()> submitted_;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit

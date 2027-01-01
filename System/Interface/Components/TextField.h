// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Foundation/Animator.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

enum class TextFieldKind { Plain, Password };

// How a field stands on its surface: a box among other controls, or alone and
// centred, as where signing in.
enum class TextFieldLook { Box, Pill };

// One line of text. A tap puts the cursor where it lands, and text dropped on it
// is inserted there; held and moved, a selection is dragged. It takes keys, from a
// keyboard or an on-screen one, and the changes of an input method. While focused it asks the
// system for text input, which raises the system's on-screen keyboard. A password keeps its text in
// one buffer, which is wiped when the text is replaced or the field destroyed. Focus shows as the
// caret on a slightly lifted fill; an outline marks it only when a keyboard brought it there, and
// an error has its own.
class TextField : public View {
 public:
  static constexpr std::size_t kMaxBytes = 512;

  explicit TextField(std::string placeholder, TextFieldKind kind = TextFieldKind::Plain);
  ~TextField() override;

  const std::string& text() const { return text_; }
  // The cursor, in bytes of text().
  std::size_t cursor() const { return cursor_; }
  // Selects the bytes between two positions, with the cursor at the end.
  void select(std::size_t from, std::size_t to);
  void setText(std::string text);
  void clear() { setText({}); }
  void setPlaceholder(std::string placeholder);
  // Shown in place of the placeholder, in the error colour, until something is
  // typed; empty to show the placeholder again.
  void setError(std::string error);
  // A short shake, as for a rejected password.
  void shake();
  void setLook(TextFieldLook look);

  // Typing changes nothing; setText() still does.
  void setReadOnly(bool readOnly) { readOnly_ = readOnly; }
  // False where the clipboard must not reach the field, as on the lock screen.
  void setClipboard(bool allowed) { clipboard_ = allowed; }
  bool hasSelection() const { return anchor_ && *anchor_ != cursor_; }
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
  bool focusable() const override { return true; }
  bool onFrame(Time now) override;
  std::optional<DragAction> dragOver(const Drag& drag, SkPoint point) override;
  void dragLeft() override;
  void dropped(const Drag& drag, SkPoint point) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  void wipe();
  bool takesDrop(const Drag& drag) const;
  // The position in the text nearest to x, in the field's coordinates.
  std::size_t positionAt(float x) const;
  void dragSelection(int touch);
  void insert(const std::string& text);
  // The selected bytes, in order.
  std::pair<std::size_t, std::size_t> selection() const;
  // Removes what is selected; false when nothing is.
  bool eraseSelection();
  // Moves the cursor, extending the selection or dropping it.
  void moveTo(std::size_t position, bool extend);
  // Ctrl+A, C, X and V.
  bool handleShortcut(const KeyEvent& event);
  // A position in the text as a position in the text as shown.
  std::size_t shownOffset(std::size_t position) const;
  void erase(std::size_t from, std::size_t to);
  // The start of the character before or after a position.
  std::size_t previous(std::size_t position) const;
  std::size_t next(std::size_t position) const;
  // The text as shown, and where the cursor and preedit end in it.
  std::string shown(std::size_t& caret) const;
  // Lays out the shown text; returns the caret's position within the field.
  float caretPosition(const Appearance& appearance) const;
  TextStyle style(const Appearance& appearance, ColorRole color) const;
  // Where the shown text starts: at the side, or in the middle of a pill.
  float textStart() const;
  float cornerRadius(const Appearance& appearance) const;
  void changed();
  void moved();

  std::string placeholder_;
  std::string error_;
  Animator shake_{0, 0.002F};
  TextFieldKind kind_;
  TextFieldLook look_ = TextFieldLook::Box;
  std::string text_;
  std::string preedit_;
  std::size_t cursor_ = 0;
  std::optional<std::size_t> anchor_;  // the other end of the selection
  bool clipboard_ = true;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  bool systemKeyboard_ = true;
  bool readOnly_ = false;
  TapRecognizer tap_;
  HoldRecognizer hold_;  // of the selection, which may be dragged
  foundation::Source holdTimer_;
  std::optional<std::size_t> dropAt_;  // where a drag over the field would put text
  std::function<void(const std::string&)> changed_;
  std::function<void()> submitted_;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit

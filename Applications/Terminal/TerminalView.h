// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The terminal screen: libvterm emulates the terminal, this draws its cells with
// scrollback and selection, and a row of the keys that a touch keyboard lacks.
#pragma once

#include <vterm.h>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Applications/Terminal/Pty.h"
#include "Interface/Components/Button.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkFont.h"

namespace veyrune::interface {

class TerminalView final : public toolkit::View {
 public:
  struct Clipboard {
    std::function<void(std::string)> copy;
    std::function<void(std::function<void(std::string)>)> paste;
  };

  // topInset keeps the toolbar clear of the status bar; exited is called when
  // the shell ends, and may destroy the view.
  TerminalView(foundation::MainLoop& loop, Clipboard clipboard, std::function<void()> exited,
               float topInset);
  ~TerminalView() override;

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool handleKey(const toolkit::KeyEvent& event) override;
  void handleTextInput(const toolkit::TextInputEvent& event) override;
  std::optional<toolkit::TextInputState> textInput() const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  using Line = std::vector<VTermScreenCell>;
  // A cell by its line in the scrollback and screen together, and its column.
  struct Position {
    int line = 0;
    int column = 0;
  };

  void start();
  SkRect grid() const;
  const VTermScreenCell* cell(int line, int column, VTermScreenCell& storage) const;
  Position positionAt(SkPoint point) const;
  std::string selectedText() const;
  void send(const std::string& bytes);
  void flushOutput();
  void pushLine(int columns, const VTermScreenCell* cells);
  int popLine(int columns, VTermScreenCell* cells);

  foundation::MainLoop& loop_;
  Clipboard clipboard_;
  std::function<void()> exited_;
  float topInset_;
  VTerm* terminal_ = nullptr;
  VTermScreen* screen_ = nullptr;
  std::unique_ptr<Pty> pty_;
  std::deque<Line> scrollback_;
  int rows_ = 0;
  int columns_ = 0;
  SkFont font_;
  float cellWidth_ = 8;
  float cellHeight_ = 16;
  float baseline_ = 12;
  int scroll_ = 0;  // lines above the bottom
  VTermPos cursor_ = {0, 0};
  bool cursorVisible_ = true;
  bool control_ = false;  // the sticky Ctrl key
  bool typing_ = false;   // the terminal was tapped

  toolkit::Linear* toolbar_ = nullptr;
  toolkit::Linear* keys_ = nullptr;
  toolkit::Button* controlKey_ = nullptr;
  toolkit::Button* copy_ = nullptr;

  toolkit::LongPressRecognizer longPress_;
  foundation::Source longPressTimer_;
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 6};
  int dragStart_ = 0;
  bool selecting_ = false;
  std::optional<std::pair<Position, Position>> selection_;
  // Lets callbacks that arrive late see that the view is gone.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace veyrune::interface

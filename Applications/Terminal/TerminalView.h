// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The terminal screen: libvterm emulates the terminal, this draws its cells with
// scrollback and selection. Keys, the on-screen keyboard's included, reach it as
// ordinary key events; Ctrl+Shift+C copies the selection and Ctrl+Shift+V pastes.
// Text dropped on it is pasted, and files as their quoted paths.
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
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkColor.h"
#include "include/core/SkFont.h"
namespace veyrune::interface {

class TerminalView final : public toolkit::View {
 public:
  struct Clipboard {
    std::function<void(std::string)> copy;
    std::function<void(std::function<void(std::string)>)> paste;
  };

  // Dark in both appearances, also behind the system bars.
  static constexpr SkColor kBackground = 0xFF101113;

  // exited is called when the shell ends, and may destroy the view.
  TerminalView(foundation::MainLoop& loop, Clipboard clipboard, std::function<void()> exited);
  ~TerminalView() override;

  // Calls done once the shell has written, as its prompt, or could not start. A
  // later call replaces one that still waits.
  void whenReady(std::function<void()> done);
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool handleKey(const toolkit::KeyEvent& event) override;
  void handleTextInput(const toolkit::TextInputEvent& event) override;
  std::optional<toolkit::TextInputState> textInput() const override;
  std::optional<toolkit::DragAction> dragOver(const toolkit::Drag& drag, SkPoint point) override;
  void dropped(const toolkit::Drag& drag, SkPoint point) override;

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
  void copy();
  void paste();
  // As pasted, bracketed where the program asks for that.
  void insert(const std::string& text);
  void send(const std::string& bytes);
  void flushOutput();
  void pushLine(int columns, const VTermScreenCell* cells);
  int popLine(int columns, VTermScreenCell* cells);

  foundation::MainLoop& loop_;
  Clipboard clipboard_;
  std::function<void()> exited_;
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
  bool typing_ = false;   // the terminal was tapped
  bool written_ = false;  // the shell has written, or cannot
  std::function<void()> ready_;
  bool keepSelection_ = false;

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

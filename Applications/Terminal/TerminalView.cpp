// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Terminal/TerminalView.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

#include "Interface/Toolkit/Input.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkPaint.h"
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"

namespace veyrune::interface {
namespace {

constexpr std::size_t kScrollback = 2000;
constexpr float kPadding = 6;
constexpr float kFontSize = 13;

// The text of the terminal, on its dark background.
constexpr SkColor kForeground = 0xFFE9E6E0;
constexpr SkColor kSelection = 0x664C7DF0;

sk_sp<SkTypeface> monospace() {
  static const sk_sp<SkTypeface> face = [] {
    const sk_sp<SkFontMgr> manager =
        SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType());
    return manager->matchFamilyStyle("monospace", SkFontStyle::Normal());
  }();
  return face;
}

std::string utf8(std::uint32_t c) {
  std::string text;
  if (c < 0x80) {
    text += static_cast<char>(c);
  } else if (c < 0x800) {
    text += static_cast<char>(0xC0 | (c >> 6));
    text += static_cast<char>(0x80 | (c & 0x3F));
  } else if (c < 0x10000) {
    text += static_cast<char>(0xE0 | (c >> 12));
    text += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (c & 0x3F));
  } else {
    text += static_cast<char>(0xF0 | (c >> 18));
    text += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
    text += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (c & 0x3F));
  }
  return text;
}

}  // namespace

TerminalView::TerminalView(foundation::MainLoop& loop, Clipboard clipboard,
                           std::function<void()> exited)
    : loop_(loop),
      clipboard_(std::move(clipboard)),
      exited_(std::move(exited)),
      font_(monospace(), kFontSize) {
  font_.setSubpixel(true);
  SkFontMetrics metrics{};
  cellHeight_ = std::ceil(font_.getMetrics(&metrics));
  baseline_ = std::ceil(-metrics.fAscent);
  cellWidth_ = std::max(font_.measureText("M", 1, SkTextEncoding::kUTF8), 4.0F);
}

TerminalView::~TerminalView() {
  pty_.reset();
  if (terminal_) {
    vterm_free(terminal_);
  }
}

SkRect TerminalView::grid() const {
  return SkRect::MakeLTRB(kPadding, 0, size().width() - kPadding, size().height());
}

void TerminalView::layoutChildren(const toolkit::Appearance&) {
  const int rows = std::max(2, static_cast<int>(grid().height() / cellHeight_));
  const int columns = std::max(10, static_cast<int>(grid().width() / cellWidth_));
  if (rows == rows_ && columns == columns_) {
    return;
  }
  // A selection stays where it is while only the number of rows changes, as the
  // keyboard comes or goes; a new width moves the text.
  if (columns != columns_) {
    selection_.reset();
  }
  rows_ = rows;
  columns_ = columns;
  if (terminal_) {
    vterm_set_size(terminal_, rows_, columns_);
    vterm_screen_flush_damage(screen_);
    pty_->resize(rows_, columns_);
  } else {
    start();
  }
}

void TerminalView::start() {
  terminal_ = vterm_new(rows_, columns_);
  vterm_set_utf8(terminal_, 1);
  screen_ = vterm_obtain_screen(terminal_);
  static const VTermScreenCallbacks callbacks = {
      .damage =
          [](VTermRect, void* self) {
            static_cast<TerminalView*>(self)->invalidate();
            return 1;
          },
      .moverect = nullptr,
      .movecursor =
          [](VTermPos position, VTermPos, int visible, void* self) {
            auto* view = static_cast<TerminalView*>(self);
            view->cursor_ = position;
            view->cursorVisible_ = visible != 0;
            view->invalidate();
            return 1;
          },
      .settermprop = [](VTermProp, VTermValue*, void*) { return 1; },
      .bell = nullptr,
      .resize = nullptr,
      .sb_pushline =
          [](int count, const VTermScreenCell* cells, void* self) {
            static_cast<TerminalView*>(self)->pushLine(count, cells);
            return 1;
          },
      .sb_popline =
          [](int count, VTermScreenCell* cells, void* self) {
            return static_cast<TerminalView*>(self)->popLine(count, cells);
          },
      .sb_clear =
          [](void* self) {
            static_cast<TerminalView*>(self)->scrollback_.clear();
            return 1;
          },
  };
  vterm_screen_set_callbacks(screen_, &callbacks, this);
  vterm_screen_enable_altscreen(screen_, 1);
  VTermColor foreground;
  VTermColor background;
  const auto set = [](VTermColor& target, SkColor color) {
    vterm_color_rgb(&target, static_cast<std::uint8_t>(SkColorGetR(color)),
                    static_cast<std::uint8_t>(SkColorGetG(color)),
                    static_cast<std::uint8_t>(SkColorGetB(color)));
  };
  set(foreground, kForeground);
  set(background, kBackground);
  vterm_screen_set_default_colors(screen_, &foreground, &background);
  vterm_screen_reset(screen_, 1);

  auto spawned = Pty::spawn(loop_, rows_, columns_,
                            {.output =
                                 [this](std::string_view bytes) {
                                   vterm_input_write(terminal_, bytes.data(), bytes.size());
                                   vterm_screen_flush_damage(screen_);
                                   // Replies of the terminal, such as to a cursor position query.
                                   flushOutput();
                                   written_ = true;
                                   if (const auto done = std::exchange(ready_, nullptr)) {
                                     done();
                                   }
                                 },
                             .exited =
                                 [this, alive = std::weak_ptr<bool>(alive_)] {
                                   if (!alive.expired()) {
                                     const auto exited = exited_;
                                     exited();
                                   }
                                 }});
  if (!spawned) {
    const std::string message = "Cannot start a shell: " + spawned.error().message;
    vterm_input_write(terminal_, message.data(), message.size());
    written_ = true;
    return;
  }
  pty_ = std::move(spawned).value();
  if (auto* target = host()) {
    target->focus(this);
  }
}

void TerminalView::flushOutput() {
  char buffer[1024];
  std::size_t count = 0;
  while ((count = vterm_output_read(terminal_, buffer, sizeof(buffer))) > 0) {
    if (pty_) {
      pty_->write({buffer, count});
    }
  }
}

void TerminalView::send(const std::string& bytes) {
  scroll_ = 0;
  // Characters typed, which libvterm encodes; a paste is marked by the caller.
  std::size_t i = 0;
  while (i < bytes.size()) {
    const auto first = static_cast<unsigned char>(bytes[i]);
    const int length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    std::uint32_t c = length == 1 ? first : first & (0x3FU >> (length - 1));
    for (int j = 1; j < length && i + static_cast<std::size_t>(j) < bytes.size(); ++j) {
      c = (c << 6) | (static_cast<unsigned char>(bytes[i + static_cast<std::size_t>(j)]) & 0x3FU);
    }
    i += static_cast<std::size_t>(length);
    if (c == '\n') {
      vterm_keyboard_key(terminal_, VTERM_KEY_ENTER, VTERM_MOD_NONE);
    } else {
      vterm_keyboard_unichar(terminal_, c, VTERM_MOD_NONE);
    }
    flushOutput();
  }
}

void TerminalView::whenReady(std::function<void()> done) {
  if (written_) {
    done();
  } else {
    ready_ = std::move(done);
  }
}

bool TerminalView::handleKey(const toolkit::KeyEvent& event) {
  // Back ends a selection; the shell has nowhere else to go back to.
  if (event.keysym == XKB_KEY_XF86Back) {
    if (!event.pressed || !selection_) {
      return false;
    }
    selection_.reset();
    invalidate();
    return true;
  }
  // Super belongs to the system.
  if (!terminal_ || event.logo) {
    return false;
  }
  if (!event.pressed) {
    return true;
  }
  // The on-screen keyboard types characters without a symbol.
  std::uint32_t symbol =
      event.keysym != 0 || event.text.size() != 1
          ? event.keysym
          : static_cast<std::uint32_t>(static_cast<unsigned char>(event.text.front()));
  if (event.control && event.shift && (symbol == XKB_KEY_c || symbol == XKB_KEY_C)) {
    copy();
    return true;
  }
  if (event.control && event.shift && (symbol == XKB_KEY_v || symbol == XKB_KEY_V)) {
    paste();
    return true;
  }

  // Shift changes nothing that Enter, Backspace or Escape send, unless Ctrl is
  // held too: libvterm would send sequences that shells do not read.
  const bool plain =
      !event.control && (event.keysym == XKB_KEY_Return || event.keysym == XKB_KEY_KP_Enter ||
                         event.keysym == XKB_KEY_BackSpace || event.keysym == XKB_KEY_Escape);
  const auto modifier = static_cast<VTermModifier>((event.shift && !plain ? VTERM_MOD_SHIFT : 0) |
                                                   (event.alt ? VTERM_MOD_ALT : 0) |
                                                   (event.control ? VTERM_MOD_CTRL : 0));
  int code = VTERM_KEY_NONE;
  switch (event.keysym) {
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
      code = VTERM_KEY_ENTER;
      break;
    case XKB_KEY_BackSpace:
      code = VTERM_KEY_BACKSPACE;
      break;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
      code = VTERM_KEY_TAB;
      break;
    case XKB_KEY_Escape:
      code = VTERM_KEY_ESCAPE;
      break;
    case XKB_KEY_Up:
      code = VTERM_KEY_UP;
      break;
    case XKB_KEY_Down:
      code = VTERM_KEY_DOWN;
      break;
    case XKB_KEY_Left:
      code = VTERM_KEY_LEFT;
      break;
    case XKB_KEY_Right:
      code = VTERM_KEY_RIGHT;
      break;
    case XKB_KEY_Home:
      code = VTERM_KEY_HOME;
      break;
    case XKB_KEY_End:
      code = VTERM_KEY_END;
      break;
    case XKB_KEY_Insert:
      code = VTERM_KEY_INS;
      break;
    case XKB_KEY_Delete:
      code = VTERM_KEY_DEL;
      break;
    case XKB_KEY_Page_Up:
      code = VTERM_KEY_PAGEUP;
      break;
    case XKB_KEY_Page_Down:
      code = VTERM_KEY_PAGEDOWN;
      break;
    default:
      if (event.keysym >= XKB_KEY_F1 && event.keysym <= XKB_KEY_F12) {
        code = VTERM_KEY_FUNCTION(static_cast<int>(event.keysym - XKB_KEY_F1) + 1);
      }
      break;
  }

  scroll_ = 0;
  if (code != VTERM_KEY_NONE) {
    vterm_keyboard_key(terminal_, static_cast<VTermKey>(code), modifier);
  } else if ((event.control || event.alt) && symbol >= 0x20 && symbol < 0x7F) {
    // Combinations take the character of the key: a letter in lower case with
    // Ctrl, and as Shift makes it with Alt alone.
    if (symbol < 0x80 && std::isalpha(static_cast<int>(symbol)) != 0) {
      symbol = static_cast<std::uint32_t>(event.shift && !event.control
                                              ? std::toupper(static_cast<int>(symbol))
                                              : std::tolower(static_cast<int>(symbol)));
    }
    vterm_keyboard_unichar(terminal_, symbol, modifier);
  } else if (!event.text.empty()) {
    send(event.text);
  } else {
    return false;
  }
  flushOutput();
  invalidate();
  return true;
}

void TerminalView::copy() {
  if (selection_) {
    clipboard_.copy(selectedText());
    selection_.reset();
    invalidate();
  }
}

void TerminalView::paste() {
  clipboard_.paste([this, alive = std::weak_ptr<bool>(alive_)](const std::string& text) {
    if (!alive.expired()) {
      insert(text);
    }
  });
}

void TerminalView::insert(const std::string& text) {
  if (!terminal_ || text.empty()) {
    return;
  }
  vterm_keyboard_start_paste(terminal_);
  send(text);
  vterm_keyboard_end_paste(terminal_);
  flushOutput();
  invalidate();
}

std::optional<toolkit::DragAction> TerminalView::dragOver(const toolkit::Drag& drag, SkPoint) {
  if (!toolkit::carriesText(drag)) {
    return std::nullopt;
  }
  return toolkit::DragAction::Copy;
}

void TerminalView::dropped(const toolkit::Drag& drag, SkPoint) {
  const bool files = drag.type == toolkit::kFileDragType || drag.type == toolkit::kUriDragType;
  std::string text;
  for (const std::string& item : toolkit::droppedItems(drag)) {
    // Quoting does not keep a name's control characters from the line editor,
    // which could run what follows them.
    if (files && std::any_of(item.begin(), item.end(), [](char each) {
          return static_cast<unsigned char>(each) < 0x20 || each == 0x7F;
        })) {
      continue;
    }
    if (!files) {
      text += item;
      continue;
    }
    // Quoted for the shell, so that a name is never run as a command.
    text += '\'';
    for (const char each : item) {
      text += each == '\'' ? std::string("'\\''") : std::string(1, each);
    }
    text += "' ";
  }
  insert(text);
}

void TerminalView::handleTextInput(const toolkit::TextInputEvent& event) {
  if (terminal_ && !event.commit.empty()) {
    send(event.commit);
  }
}

std::optional<toolkit::TextInputState> TerminalView::textInput() const {
  // Focused from the start for a hardware keyboard, but without text input until
  // tapped, so that the on-screen keyboard does not come up by itself.
  if (!typing_) {
    return std::nullopt;
  }
  return toolkit::TextInputState{};
}

void TerminalView::pushLine(int count, const VTermScreenCell* cells) {
  scrollback_.emplace_back(cells, cells + count);
  if (scrollback_.size() > kScrollback) {
    scrollback_.pop_front();
  }
  if (scroll_ > 0) {
    scroll_ = std::min(scroll_ + 1, static_cast<int>(scrollback_.size()));
  }
}

int TerminalView::popLine(int count, VTermScreenCell* cells) {
  if (scrollback_.empty()) {
    return 0;
  }
  const Line& line = scrollback_.back();
  for (int i = 0; i < count; ++i) {
    if (i < static_cast<int>(line.size())) {
      cells[i] = line[static_cast<std::size_t>(i)];
    } else {
      cells[i] = VTermScreenCell{};
      cells[i].width = 1;
    }
  }
  scrollback_.pop_back();
  return 1;
}

const VTermScreenCell* TerminalView::cell(int line, int column, VTermScreenCell& storage) const {
  const int history = static_cast<int>(scrollback_.size());
  if (line < 0 || column < 0) {
    return nullptr;
  }
  if (line < history) {
    const Line& kept = scrollback_[static_cast<std::size_t>(line)];
    return column < static_cast<int>(kept.size()) ? &kept[static_cast<std::size_t>(column)]
                                                  : nullptr;
  }
  if (!screen_ || !vterm_screen_get_cell(screen_, {line - history, column}, &storage)) {
    return nullptr;
  }
  return &storage;
}

TerminalView::Position TerminalView::positionAt(SkPoint point) const {
  const SkRect area = grid();
  const int row = std::clamp(static_cast<int>((point.y() - area.top()) / cellHeight_), 0,
                             std::max(rows_ - 1, 0));
  const int column = std::clamp(static_cast<int>((point.x() - area.left()) / cellWidth_), 0,
                                std::max(columns_ - 1, 0));
  return {static_cast<int>(scrollback_.size()) - scroll_ + row, column};
}

std::string TerminalView::selectedText() const {
  if (!selection_) {
    return {};
  }
  auto [from, to] = *selection_;
  if (to.line < from.line || (to.line == from.line && to.column < from.column)) {
    std::swap(from, to);
  }
  std::string text;
  for (int line = from.line; line <= to.line; ++line) {
    std::string row;
    const int first = line == from.line ? from.column : 0;
    const int last = line == to.line ? to.column : columns_ - 1;
    for (int column = first; column <= last; ++column) {
      VTermScreenCell storage{};
      const VTermScreenCell* found = cell(line, column, storage);
      if (!found || found->chars[0] == 0) {
        row += ' ';
        continue;
      }
      if (found->chars[0] == static_cast<std::uint32_t>(-1)) {
        continue;  // the second half of a wide character
      }
      for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && found->chars[i] != 0; ++i) {
        row += utf8(found->chars[i]);
      }
    }
    row.erase(row.find_last_not_of(' ') + 1);
    text += row;
    if (line != to.line) {
      text += '\n';
    }
  }
  return text;
}

toolkit::EventResult TerminalView::handle(const toolkit::TouchEvent& event) {
  const toolkit::DragRecognizer::State state = drag_.handle(event);
  longPress_.handle(event);
  if (event.phase == toolkit::TouchPhase::Down) {
    dragStart_ = scroll_;
    selecting_ = false;
    const SkPoint at = event.position;
    longPressTimer_ = after(std::chrono::milliseconds(500), [this, at] {
      if (drag_.state() != toolkit::DragRecognizer::State::Dragging) {
        selecting_ = true;
        const Position start = positionAt(at);
        selection_ = {start, start};
        invalidate();
      }
    });
    return toolkit::EventResult::Handled;
  }
  if (event.phase == toolkit::TouchPhase::Motion) {
    if (selecting_ && selection_) {
      selection_->second = positionAt(event.position);
      invalidate();
    } else if (state == toolkit::DragRecognizer::State::Dragging) {
      longPressTimer_.reset();
      scroll_ = std::clamp(dragStart_ + static_cast<int>(drag_.translation() / cellHeight_), 0,
                           static_cast<int>(scrollback_.size()));
      invalidate();
    }
    return toolkit::EventResult::Captured;
  }
  longPressTimer_.reset();
  if (event.phase == toolkit::TouchPhase::Up && !selecting_ &&
      state != toolkit::DragRecognizer::State::Finished) {
    // The first tap after selecting keeps the selection, as it opens the
    // keyboard whose keys copy it.
    if (!std::exchange(keepSelection_, false)) {
      selection_.reset();
    }
    // A tap on the terminal asks for the keyboard, as on a text field.
    typing_ = true;
    if (auto* target = host()) {
      target->focus(this);
    }
    invalidate();
  }
  if (event.phase == toolkit::TouchPhase::Up && selecting_) {
    keepSelection_ = true;
  }
  selecting_ = false;
  return toolkit::EventResult::Handled;
}

void TerminalView::paint(SkCanvas& canvas, const toolkit::Appearance&) const {
  SkPaint paint;
  paint.setColor(kBackground);
  canvas.drawRect(localBounds(), paint);
  const SkRect area = grid();
  if (!terminal_) {
    return;
  }
  canvas.save();
  canvas.clipRect(area);
  const int history = static_cast<int>(scrollback_.size());
  std::optional<std::pair<Position, Position>> marked = selection_;
  if (marked && (marked->second.line < marked->first.line ||
                 (marked->second.line == marked->first.line &&
                  marked->second.column < marked->first.column))) {
    std::swap(marked->first, marked->second);
  }
  const auto selected = [&marked](int line, int column) {
    if (!marked) {
      return false;
    }
    const auto& [from, to] = *marked;
    return (line > from.line || (line == from.line && column >= from.column)) &&
           (line < to.line || (line == to.line && column <= to.column));
  };
  for (int row = 0; row < rows_; ++row) {
    const int line = history - scroll_ + row;
    const float y = area.top() + static_cast<float>(row) * cellHeight_;
    for (int column = 0; column < columns_; ++column) {
      VTermScreenCell storage{};
      const VTermScreenCell* found = cell(line, column, storage);
      if (!found) {
        continue;
      }
      VTermColor foreground = found->fg;
      VTermColor background = found->bg;
      vterm_screen_convert_color_to_rgb(screen_, &foreground);
      vterm_screen_convert_color_to_rgb(screen_, &background);
      SkColor ink = SkColorSetRGB(foreground.rgb.red, foreground.rgb.green, foreground.rgb.blue);
      SkColor paper = SkColorSetRGB(background.rgb.red, background.rgb.green, background.rgb.blue);
      const bool cursorHere =
          scroll_ == 0 && cursorVisible_ && row == cursor_.row && column == cursor_.col;
      if ((found->attrs.reverse != 0) != cursorHere) {
        std::swap(ink, paper);
      }
      const float x = area.left() + static_cast<float>(column) * cellWidth_;
      const float width = cellWidth_ * static_cast<float>(std::max<int>(found->width, 1));
      if (paper != kBackground) {
        paint.setColor(paper);
        canvas.drawRect(SkRect::MakeXYWH(x, y, width + 0.5F, cellHeight_), paint);
      }
      if (selected(line, column)) {
        paint.setColor(kSelection);
        canvas.drawRect(SkRect::MakeXYWH(x, y, width + 0.5F, cellHeight_), paint);
      }
      if (found->chars[0] == 0 || found->chars[0] == static_cast<std::uint32_t>(-1) ||
          found->chars[0] == ' ') {
        continue;
      }
      std::string text;
      for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && found->chars[i] != 0; ++i) {
        text += utf8(found->chars[i]);
      }
      paint.setColor(ink);
      paint.setAntiAlias(true);
      SkFont font = font_;
      font.setEmbolden(found->attrs.bold != 0);
      canvas.drawSimpleText(text.data(), text.size(), SkTextEncoding::kUTF8, x, y + baseline_, font,
                            paint);
      if (found->attrs.underline != 0) {
        canvas.drawRect(SkRect::MakeXYWH(x, y + baseline_ + 2, width, 1), paint);
      }
    }
  }
  canvas.restore();
}

}  // namespace veyrune::interface

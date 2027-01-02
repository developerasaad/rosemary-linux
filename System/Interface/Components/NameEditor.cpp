// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/NameEditor.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Shapes.h"

namespace veyrune::toolkit {
namespace {

constexpr float kHeight = 40;
constexpr float kMinWidth = 200;
constexpr float kMargin = 8;
// The text of the field starts this far in, as the name it replaces did.
constexpr float kTextInset = 16;
constexpr float kOutline = 2;
constexpr float kGap = 4;

}  // namespace

NameEditor::NameEditor() {
  auto card = std::make_unique<Panel>(ColorRole::SurfaceRaised, 12.0F, Insets::symmetric(12, 8));
  problem_ = &card->emplace<Label>("", TextRole::Label, ColorRole::Error);
  problem_->setMaxLines(3);
  card->setVisible(false);
  card_ = &add(std::move(card));
  setVisible(false);
}

void NameEditor::edit(NameRequest request) {
  cancel();
  request_ = std::move(request);
  auto field = std::make_unique<TextField>("Name");
  field_ = &add(std::move(field));
  field_->setText(request_->initial);
  field_->select(0, std::min(request_->selected, field_->text().size()));
  field_->setOnSubmit([this] { confirm(); });
  field_->setOnChange([this](const std::string& name) {
    // Said as it is typed, except that a name not yet typed is not wrong.
    showProblem(request_ && request_->problem && !name.empty() && name != request_->initial
                    ? request_->problem(name)
                    : std::string());
    if (request_ && request_->changed) {
      request_->changed(name);
    }
  });
  card_->setVisible(false);
  setVisible(true);
  requestLayout();
  field_->focus();
  invalidate();
}

void NameEditor::showProblem(const std::string& problem) {
  problem_->setText(problem);
  card_->setVisible(!problem.empty());
  requestLayout();
}

bool NameEditor::confirm() {
  if (!request_ || !field_) {
    return true;
  }
  const std::string name = field_->text();
  if (name == request_->initial && !request_->commitUnchanged) {
    finish(false);
    return true;
  }
  if (const std::string problem = request_->problem ? request_->problem(name) : std::string();
      !problem.empty()) {
    showProblem(problem);
    return false;
  }
  finish(true);
  return true;
}

void NameEditor::cancel() { finish(false); }

void NameEditor::finish(bool accept) {
  gone_.reset();
  if (!request_) {
    return;
  }
  const NameRequest request = std::move(*request_);
  request_.reset();
  const std::string name = field_ ? field_->text() : std::string();
  if (TextField* field = std::exchange(field_, nullptr)) {
    if (ViewHost* target = host(); target && target->focused() == field) {
      target->focus(nullptr);
    }
    remove(*field);
  }
  card_->setVisible(false);
  setVisible(false);
  // Last, as they may change what this is part of.
  if (accept && request.commit) {
    request.commit(name);
  }
  if (request.ended) {
    request.ended();
  }
}

void NameEditor::setInsets(float top, float bottom) {
  if (top != topInset_ || bottom != bottomInset_) {
    topInset_ = top;
    bottomInset_ = bottom;
    requestLayout();
  }
}

EventResult NameEditor::handle(const TouchEvent& event) {
  if (editing() && event.phase == TouchPhase::Down && !confirm()) {
    cancel();
  }
  return EventResult::Handled;
}

bool NameEditor::handleKey(const KeyEvent& event) {
  if (editing() && (event.keysym == XKB_KEY_Escape || event.keysym == XKB_KEY_XF86Back)) {
    if (event.pressed) {
      cancel();
    }
    return true;
  }
  return false;
}

void NameEditor::layoutChildren(const Appearance& appearance) {
  if (!request_ || !field_) {
    return;
  }
  std::optional<SkRect> anchor = request_->anchor ? request_->anchor() : std::nullopt;
  if (!anchor) {
    // Not while the tree is laid out.
    if (!gone_) {
      gone_ = after(std::chrono::milliseconds(0), [this] {
        gone_.reset();
        cancel();
      });
    }
    return;
  }
  const SkPoint origin = originInSurface();
  anchor->offset(-origin.x(), -origin.y());
  const SkRect room =
      SkRect::MakeLTRB(kMargin, topInset_ + kMargin, std::max(size().width() - kMargin, kMargin),
                       std::max(size().height() - bottomInset_ - kMargin, topInset_ + kMargin));
  const float width = std::min(std::max(anchor->width() + 2 * kTextInset, kMinWidth), room.width());
  float left = request_->centred ? anchor->centerX() - width / 2 : anchor->left() - kTextInset;
  left = std::clamp(left, room.left(), std::max(room.right() - width, room.left()));
  const float top = std::clamp(anchor->centerY() - kHeight / 2, room.top(),
                               std::max(room.bottom() - kHeight, room.top()));
  field_->measure({width, kHeight}, appearance);
  field_->arrange(SkRect::MakeXYWH(left, top, width, kHeight), appearance);
  if (card_->visible()) {
    const SkSize wanted = card_->measure({width, 96}, appearance);
    const float below = top + kHeight + kGap;
    const float at =
        below + wanted.height() <= room.bottom() ? below : top - kGap - wanted.height();
    card_->arrange(SkRect::MakeXYWH(left, at, width, wanted.height()), appearance);
  }
}

void NameEditor::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (!field_) {
    return;
  }
  // An outline that sets the field apart from what lies around it.
  fillRect(canvas, field_->bounds().makeOutset(kOutline, kOutline),
           appearance.metrics.radiusSmall + kOutline, appearance.color(ColorRole::Accent));
}

}  // namespace veyrune::toolkit

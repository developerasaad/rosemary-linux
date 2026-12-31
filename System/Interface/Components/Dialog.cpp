// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Dialog.h"

#include <string.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {
namespace {

constexpr float kMargin = 20;
constexpr float kRadius = 28;
// Android's dialog launch and return.
constexpr float kSeconds = 0.5F;
// A dialog without an origin grows by this part of its size.
constexpr float kGrowth = 0.05F;
// The content shows once the card has nearly its place.
constexpr float kContentFrom = 0.6F;

float mix(float from, float to, float part) { return from + (to - from) * part; }

SkColor mix(SkColor from, SkColor to, float part) {
  const auto channel = [part](U8CPU a, U8CPU b) {
    return static_cast<U8CPU>(std::lround(mix(static_cast<float>(a), static_cast<float>(b), part)));
  };
  return SkColorSetARGB(
      channel(SkColorGetA(from), SkColorGetA(to)), channel(SkColorGetR(from), SkColorGetR(to)),
      channel(SkColorGetG(from), SkColorGetG(to)), channel(SkColorGetB(from), SkColorGetB(to)));
}

bool contains(const View& root, const View* wanted) {
  if (&root == wanted) {
    return true;
  }
  for (const auto& child : root.children()) {
    if (contains(*child, wanted)) {
      return true;
    }
  }
  return false;
}

}  // namespace

Dialogs::Dialogs() { setVisible(false); }

std::uint64_t Dialogs::show(DialogRequest request) {
  if (open_ && !request.key.empty() && request.key == request_.key) {
    return id_;
  }
  reject(false);
  // A dialog still leaving goes at once.
  finish();
  previous_ = host() ? host()->focused() : nullptr;
  request_ = std::move(request);
  origin_ = request_.origin;
  list_ = !request_.choices.empty() || static_cast<bool>(request_.content);
  const std::uint64_t id = ++id_;

  // The card's background is painted here, as it changes shape on the way.
  Panel& card = emplace<Panel>(std::nullopt, kRadius, Insets::all(20));
  card_ = &card;
  Linear& column = card.emplace<Linear>(Axis::Vertical, 12.0F);
  content_ = &column;
  Label& title = column.emplace<Label>(request_.title, TextRole::Headline);
  title.setMaxLines(2);
  if (!request_.message.empty()) {
    Label& message =
        column.emplace<Label>(request_.message, TextRole::Label, ColorRole::TextSecondary);
    message.setMaxLines(6);
  }
  for (const DialogField& field : request_.fields) {
    TextField& added = column.emplace<TextField>(
        field.placeholder, field.secret ? TextFieldKind::Password : TextFieldKind::Plain);
    if (!field.initial.empty()) {
      added.setText(field.initial);
    }
    added.setOnSubmit([this] {
      std::vector<std::string> values;
      for (const TextField* each : fields_) {
        values.push_back(each->text());
      }
      accept(std::move(values));
    });
    fields_.push_back(&added);
  }
  if (!request_.choices.empty()) {
    List& list = column.emplace<List>();
    list.setFlex(1);
    for (std::size_t i = 0; i < request_.choices.size(); ++i) {
      auto row = std::make_unique<ListRow>(request_.choices[i]);
      if (request_.selected == i) {
        row->setTrailing(Trailing::Check);
      }
      row->setOnClick([this, i] { accept({std::to_string(i)}); });
      list.addRow(std::move(row));
    }
  }
  if (request_.content) {
    ScrollView& scroll = column.emplace<ScrollView>();
    scroll.setFlex(1);
    scroll.setContent(request_.content());
  }
  Linear& buttons = column.emplace<Linear>(Axis::Horizontal, 12.0F);
  if (!request_.reject.empty()) {
    Button& button = buttons.emplace<Button>(request_.reject, ButtonStyle::Tonal);
    button.setFlex(1);
    button.setOnClick([this] { reject(); });
  }
  if (!request_.accept.empty()) {
    Button& button = buttons.emplace<Button>(request_.accept, ButtonStyle::Filled);
    button.setFlex(1);
    button.setOnClick([this] {
      std::vector<std::string> values;
      for (const TextField* each : fields_) {
        values.push_back(each->text());
      }
      accept(std::move(values));
    });
  }
  open_ = true;
  setVisible(true);
  requestLayout();
  progress_.set(0);
  progress_.to(1, foundation::Curve::emphasized(kSeconds));
  animate();
  apply();
  // Nothing behind the dialog takes keys or text while it is up.
  if (!fields_.empty()) {
    fields_.front()->focus();
  } else if (ViewHost* target = host()) {
    target->focus(nullptr);
  }
  if (changed_) {
    changed_();
  }
  return id;
}

void Dialogs::close(std::uint64_t id, bool animated) {
  if (open_ && id == id_) {
    dismiss(animated);
  } else if (!animated && !open_) {
    finish();
  }
}

void Dialogs::reject(bool animated) {
  if (!open_) {
    if (!animated) {
      finish();
    }
    return;
  }
  const auto rejected = ownerGone() ? std::function<void()>() : std::move(request_.rejected);
  dismiss(animated);
  if (rejected) {
    rejected();
  }
}

void Dialogs::accept(std::vector<std::string> values) {
  if (!open_) {
    return;
  }
  // Copied first: the button or field that called this belongs to the dialog.
  const auto accepted = ownerGone() ? std::function<void(const std::vector<std::string>&)>()
                                    : std::move(request_.accepted);
  dismiss(true);
  if (accepted) {
    accepted(values);
  }
  // A value may be a password.
  for (std::string& value : values) {
    explicit_bzero(value.data(), value.size());
  }
}

void Dialogs::dismiss(bool animated) {
  open_ = false;
  ViewHost* target = host();
  if (target && card_ && (!target->focused() || contains(*card_, target->focused()))) {
    const View* root = this;
    while (root->parent()) {
      root = root->parent();
    }
    target->focus(previous_ && contains(*root, previous_) ? previous_ : nullptr);
  }
  previous_ = nullptr;
  for (TextField* field : fields_) {
    field->clear();
  }
  if (card_) {
    card_->setEnabled(false);
  }
  request_ = {};
  if (animated && target) {
    progress_.to(0, foundation::Curve::emphasized(kSeconds));
  }
  // Dismissed before its first frame, there is no way back to travel.
  if (animated && target && progress_.running()) {
    animate();
    if (changed_) {
      changed_();
    }
  } else {
    finish();
  }
}

void Dialogs::finish() {
  if (open_ || !visible()) {
    return;
  }
  fields_.clear();
  if (card_) {
    remove(*std::exchange(card_, nullptr));
    content_ = nullptr;
  }
  origin_ = {};
  from_.reset();
  progress_.set(0);
  setVisible(false);
  if (changed_) {
    changed_();
  }
}

bool Dialogs::onFrame(Time now) {
  if (!progress_.running()) {
    return false;
  }
  const bool running = progress_.advance(now);
  apply();
  if (!running && !open_) {
    finish();
  }
  return running;
}

void Dialogs::apply() {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  from_ = origin_ ? origin_() : std::nullopt;
  if (from_) {
    const SkPoint own = originInSurface();
    from_->bounds.offset(-own.x(), -own.y());
  }
  if (content_) {
    content_->setOpacity(from_ ? std::clamp((p - kContentFrom) / (1 - kContentFrom), 0.0F, 1.0F)
                               : p);
  }
  invalidate();
}

bool Dialogs::ownerGone() const { return request_.owner && request_.owner->expired(); }

void Dialogs::setBottomInset(float inset) {
  if (inset != bottomInset_) {
    bottomInset_ = inset;
    requestLayout();
  }
}

void Dialogs::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  SkPaint scrim;
  scrim.setColor(appearance.color(ColorRole::Scrim));
  scrim.setAlphaf(scrim.getAlphaf() * p);
  canvas.drawRect(localBounds(), scrim);
  if (!card_) {
    return;
  }
  const SkRect to = card_->bounds();
  const SkColor surface = appearance.color(ColorRole::Surface);
  if (from_) {
    const SkRect& start = from_->bounds;
    const SkRect now =
        SkRect::MakeLTRB(mix(start.left(), to.left(), p), mix(start.top(), to.top(), p),
                         mix(start.right(), to.right(), p), mix(start.bottom(), to.bottom(), p));
    fillRect(canvas, now, mix(from_->radius, kRadius, p), mix(from_->color, surface, p));
    return;
  }
  const float inset = kGrowth * (1 - p);
  fillRect(canvas, to.makeInset(to.width() * inset, to.height() * inset), kRadius,
           SkColorSetA(surface, static_cast<U8CPU>(std::lround(SkColorGetA(surface) * p))));
}

void Dialogs::layoutChildren(const Appearance& appearance) {
  const float width = std::min(size().width() - 2 * kMargin, 420.0F);
  const float height = std::max(size().height() - bottomInset_, 0.0F);
  const float limit = std::max(height - 2 * kMargin, 0.0F);
  for (const auto& child : children()) {
    const SkSize wanted = child->measure({width, limit}, appearance);
    const float card = list_ ? limit * 0.8F : std::min(wanted.height(), limit);
    child->arrange(SkRect::MakeXYWH((size().width() - width) / 2, (height - card) / 2, width, card),
                   appearance);
  }
}

}  // namespace veyrune::toolkit

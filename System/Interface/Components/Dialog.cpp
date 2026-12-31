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
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Backdrop.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"

namespace veyrune::toolkit {
namespace {

constexpr float kMargin = 20;
constexpr float kPadding = 20;
constexpr float kRadius = 28;
// A dialog without an origin comes from this share of its size, and leaves
// shrinking by this much.
constexpr float kEnterScale = 0.9F;
constexpr float kExitShrink = 0.05F;
// Android's dialog launch from a control, and its return into it.
constexpr float kExpandSeconds = 0.45F;
constexpr float kReturnSeconds = 0.35F;
// The content of a dialog from a control shows once the card is this far along.
constexpr float kContentFrom = 0.35F;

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

// One dialog on its way in, in place or on its way out: the card's shape and its
// content.
class Dialogs::Card final : public View {
 public:
  Card(std::function<std::optional<DialogOrigin>()> origin, bool fill)
      : origin_(std::move(origin)), fill_(fill) {
    clip_ = &emplace<Clip>(*this);
    column_ = &clip_->emplace<Linear>(Axis::Vertical, 12.0F);
  }

  Linear& column() { return *column_; }
  bool fill() const { return fill_; }
  const Curve& curve() const { return curve_; }
  // Left, and arrived where it goes.
  bool gone() const { return leaving_ && !progress_.running(); }

  void open(const Appearance& appearance) {
    if (origin_) {
      from_ = origin_();
    }
    curve_ = from_ ? Curve::emphasized(kExpandSeconds) : appearance.motion.enter;
    progress_.set(0);
    progress_.to(1, curve_);
  }

  void close(const Appearance& appearance) {
    leaving_ = true;
    leftAt_ = std::clamp(progress_.value(), 0.0F, 1.0F);
    leftScale_ = scale();
    // Back into the control only while it is still there.
    if (from_ && !origin_()) {
      from_.reset();
    }
    curve_ = from_ ? Curve::emphasized(kReturnSeconds) : appearance.motion.exit;
    progress_.to(0, curve_);
    setEnabled(false);
  }

  // Laid out elsewhere: it travels there from where it was.
  void moveFrom(SkPoint change, const Appearance& appearance) {
    if (progress_.value() <= 0 || from_) {
      return;
    }
    x_.set(x_.value() + change.x());
    x_.to(0, appearance.motion.standard);
    y_.set(y_.value() + change.y());
    y_.to(0, appearance.motion.standard);
  }

  bool advance(Time now) {
    if (from_) {
      // The control may have moved, as with its drawer.
      if (std::optional<DialogOrigin> current = origin_()) {
        from_ = current;
      }
    }
    bool moving = progress_.advance(now);
    moving = x_.advance(now) || moving;
    moving = y_.advance(now) || moving;
    apply();
    return moving;
  }

  void apply() {
    const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
    setOffset({x_.value(), y_.value()});
    if (from_) {
      setOpacity(1);
      setScale(1);
      column_->setOpacity(std::clamp((p - kContentFrom) / (1 - kContentFrom), 0.0F, 1.0F));
    } else {
      setOpacity(p);
      const float share = leftAt_ > 0 ? p / leftAt_ : 0;
      setScale(leaving_ ? leftScale_ - kExitShrink * (1 - share)
                        : kEnterScale + (1 - kEnterScale) * p);
      column_->setOpacity(1);
    }
    invalidate();
  }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override {
    const Shape now = shape();
    const SkColor surface = appearance.color(ColorRole::Surface);
    const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
    fillRect(canvas, now.rect, now.radius, from_ ? mix(from_->color, surface, p) : surface);
  }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override {
    const SkSize inner = column_->measure(constraints.shrink(Insets::all(kPadding)), appearance);
    return {constraints.maxWidth, inner.height() + 2 * kPadding};
  }
  void layoutChildren(const Appearance& appearance) override {
    clip_->arrange(localBounds(), appearance);
  }

 private:
  struct Shape {
    SkRect rect;
    float radius;
  };

  // The content, kept within the card's shape.
  class Clip final : public View {
   public:
    explicit Clip(const Card& card) : card_(card) {}
    bool clipsChildren() const override { return true; }
    void clip(SkCanvas& canvas) const override {
      const Shape shape = card_.shape();
      canvas.clipPath(continuousRect(shape.rect, shape.radius), true);
    }

   protected:
    void layoutChildren(const Appearance& appearance) override {
      for (const auto& child : children()) {
        child->arrange(localBounds().makeInset(kPadding, kPadding), appearance);
      }
    }

   private:
    const Card& card_;
  };

  // Where the card is now, in its own coordinates.
  Shape shape() const {
    const SkRect to = localBounds();
    if (!from_) {
      return {to, kRadius};
    }
    const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
    const SkPoint a = toLocal({from_->bounds.left(), from_->bounds.top()});
    const SkPoint b = toLocal({from_->bounds.right(), from_->bounds.bottom()});
    return {SkRect::MakeLTRB(mix(a.x(), to.left(), p), mix(a.y(), to.top(), p),
                             mix(b.x(), to.right(), p), mix(b.y(), to.bottom(), p)),
            mix(from_->radius, kRadius, p)};
  }

  std::function<std::optional<DialogOrigin>()> origin_;
  std::optional<DialogOrigin> from_;  // in surface coordinates
  bool fill_;
  Clip* clip_ = nullptr;
  Linear* column_ = nullptr;
  Curve curve_;
  Animator progress_{0, 0.002F};
  Animator x_{0, 0.5F};
  Animator y_{0, 0.5F};
  bool leaving_ = false;
  float leftAt_ = 0;  // the progress and scale as it began to leave
  float leftScale_ = 1;
};

Dialogs::Dialogs() { setVisible(false); }

std::uint64_t Dialogs::show(DialogRequest request) {
  if (open_ && !request.key.empty() && request.key == request_.key) {
    return id_;
  }
  // The one it replaces leaves over the same backdrop.
  reject(true);
  previous_ = host() ? host()->focused() : nullptr;
  request_ = std::move(request);
  const std::uint64_t id = ++id_;

  Card& card = emplace<Card>(request_.origin, request_.fill);
  card_ = &card;
  Linear& column = card.column();
  if (!request_.title.empty()) {
    Label& title = column.emplace<Label>(request_.title, TextRole::Headline);
    title.setMaxLines(2);
  }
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
  if (!request_.accept.empty() || !request_.reject.empty()) {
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
  }
  open_ = true;
  setVisible(true);
  requestLayout();
  card.open(appearance());
  dim_.to(1, card.curve());
  animate();
  card.apply();
  invalidate();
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
    removeAll();
  }
}

void Dialogs::reject(bool animated) {
  if (!open_) {
    if (!animated) {
      removeAll();
    }
    return;
  }
  const auto rejected = ownerGone() ? std::function<void()>() : std::move(request_.rejected);
  dismiss(animated);
  if (rejected) {
    rejected();
  }
}

float Dialogs::backdrop() const { return std::clamp(dim_.value(), 0.0F, 1.0F); }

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
  fields_.clear();
  request_ = {};
  if (!animated || !target || !card_) {
    removeAll();
    return;
  }
  Card& card = *std::exchange(card_, nullptr);
  card.close(appearance());
  // A finger still on it must not answer whatever comes next.
  target->cancelTouches(card);
  leaving_.push_back(&card);
  dim_.to(0, card.curve());
  // Dismissed before its first frame, there is no way back to travel.
  if (card.gone()) {
    drop(card);
    if (leaving_.empty() && !dim_.running()) {
      removeAll();
      return;
    }
  }
  animate();
  if (changed_) {
    changed_();
  }
}

void Dialogs::drop(Card& card) {
  std::erase(leaving_, &card);
  remove(card);
}

void Dialogs::removeAll() {
  if (open_) {
    return;
  }
  if (card_) {
    remove(*std::exchange(card_, nullptr));
  }
  for (Card* card : std::exchange(leaving_, {})) {
    remove(*card);
  }
  dim_.set(0);
  if (visible()) {
    setVisible(false);
    if (changed_) {
      changed_();
    }
  }
}

bool Dialogs::onFrame(Time now) {
  bool moving = dim_.advance(now);
  if (card_) {
    moving = card_->advance(now) || moving;
  }
  for (std::size_t i = 0; i < leaving_.size();) {
    Card& card = *leaving_[i];
    const bool going = card.advance(now);
    if (card.gone()) {
      drop(card);
      continue;
    }
    moving = going || moving;
    ++i;
  }
  invalidate();
  if (!moving && !open_) {
    removeAll();
  }
  return moving;
}

bool Dialogs::ownerGone() const { return request_.owner && request_.owner->expired(); }

void Dialogs::setTopInset(float inset) {
  if (inset != topInset_) {
    topInset_ = inset;
    requestLayout();
  }
}

void Dialogs::setBottomInset(float inset) {
  if (inset != bottomInset_) {
    bottomInset_ = inset;
    requestLayout();
  }
}

void Dialogs::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (!drawsBackdrop_) {
    return;
  }
  const float dim = backdrop();
  blurBackdrop(canvas, localBounds(), dim);
  SkPaint scrim;
  scrim.setColor(appearance.color(ColorRole::Scrim));
  scrim.setAlphaf(scrim.getAlphaf() * dim);
  canvas.drawRect(localBounds(), scrim);
}

EventResult Dialogs::handle(const TouchEvent& event) {
  if (tap_.handle(event) && request_.dismissible && card_ &&
      !card_->bounds().contains(event.position.x(), event.position.y())) {
    reject();
  }
  return EventResult::Handled;
}

void Dialogs::layoutChildren(const Appearance& appearance) {
  // Leaving cards stay where they are.
  if (!card_) {
    return;
  }
  const float width = std::min(size().width() - 2 * kMargin, 420.0F);
  const float height = std::max(size().height() - topInset_ - bottomInset_, 0.0F);
  const float limit = std::max(height - 2 * kMargin, 0.0F);
  const float card =
      card_->fill() ? limit * 0.8F : std::min(card_->measure({width}, appearance).height(), limit);
  const SkRect before = card_->bounds();
  const SkRect target =
      SkRect::MakeXYWH((size().width() - width) / 2, topInset_ + (height - card) / 2, width, card);
  card_->arrange(target, appearance);
  if (!before.isEmpty() && (before.x() != target.x() || before.y() != target.y())) {
    card_->moveFrom({before.x() - target.x(), before.y() - target.y()}, appearance);
    animate();
  }
}

}  // namespace veyrune::toolkit

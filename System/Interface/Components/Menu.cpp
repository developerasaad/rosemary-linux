// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Menu.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Components/Pressable.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {
namespace {

constexpr float kRowHeight = 48;
constexpr float kSeparatorHeight = 9;
constexpr float kPadding = 6;  // above the first row and below the last
constexpr float kSide = 16;    // of a row, before its icon and after its mark
constexpr float kIcon = 22;
constexpr float kGap = 14;
constexpr float kMark = 20;
constexpr float kRadius = 18;
constexpr float kRowRadius = 12;
constexpr float kShadow = 20;  // room around a card for its shadow
constexpr float kShadowBlur = 9;
constexpr float kShadowDrop = 4;
constexpr float kShadowAlpha = 0.34F;
constexpr float kMinWidth = 184;
constexpr float kMaxWidth = 300;
constexpr float kMargin = 8;      // of a menu from the edges of its room
constexpr float kIndent = 24;     // of a submenu from the menu it opened from
constexpr float kBeneath = 0.6F;  // a menu under its submenu
constexpr float kFrom = 0.9F;     // the scale a menu grows from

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

class Separator final : public View {
 public:
  void paint(SkCanvas& canvas, const Appearance& appearance) const override {
    SkPaint paint;
    paint.setColor(appearance.color(ColorRole::Separator));
    canvas.drawRect(SkRect::MakeXYWH(kSide, size().height() / 2, size().width() - 2 * kSide, 1),
                    paint);
  }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance&) override {
    return {constraints.maxWidth, kSeparatorHeight};
  }
};

// One item: its symbol, its name and the mark of what it is set to.
class Row final : public Pressable {
 public:
  Row(const MenuItem& item, bool indented, interface::Images* images)
      : label_(item.label),
        icon_(item.icon),
        kind_(item.kind),
        checked_(item.checked),
        destructive_(item.destructive),
        submenu_(!item.submenu.empty()),
        indented_(indented),
        images_(images) {
    setEnabled(item.enabled);
  }

  // The width that shows the whole label.
  float wanted(const Appearance& appearance) const {
    block_.set(label_, style(appearance));
    return kSide + (indented_ ? kIcon + kGap : 0) + std::ceil(block_.measure(10000).width()) +
           (trails() ? kGap + kMark : 0) + kSide;
  }

  void setHighlighted(bool highlighted) {
    if (highlighted != highlighted_) {
      highlighted_ = highlighted;
      invalidate();
    }
  }

  void appearanceChanged() override {
    if (!images_ || icon_.empty()) {
      return;
    }
    images_->symbol(slot_, icon_, {}, kIcon,
                    appearance().color(destructive_ ? ColorRole::Error : ColorRole::TextPrimary),
                    [this](sk_sp<SkImage> image) {
                      image_ = std::move(image);
                      invalidate();
                    });
  }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override {
    const int saved = canvas.save();
    const float emphasis = std::max(highlighted_ ? 0.1F : 0.0F, 0.1F * pressDepth());
    if (emphasis > 0) {
      fillRect(canvas, localBounds().makeInset(kPadding, 1), kRowRadius,
               withAlpha(appearance.color(ColorRole::TextPrimary), emphasis));
    }
    if (!enabled()) {
      canvas.saveLayerAlphaf(nullptr, kDisabled);
    }
    const float middle = size().height() / 2;
    float left = kSide;
    if (indented_) {
      drawImage(canvas, image_, SkRect::MakeXYWH(left, middle - kIcon / 2, kIcon, kIcon));
      left += kIcon + kGap;
    }
    const float right = size().width() - kSide - (trails() ? kMark + kGap : 0);
    block_.set(label_, style(appearance));
    block_.paint(canvas, SkRect::MakeLTRB(left, 0, std::max(right, left), size().height()));
    const SkRect mark =
        SkRect::MakeXYWH(size().width() - kSide - kMark, middle - kMark / 2, kMark, kMark);
    if (submenu_) {
      drawGlyph(canvas, Glyph::Chevron, mark, appearance.color(ColorRole::TextSecondary));
    } else if (checked_) {
      drawGlyph(canvas, Glyph::Check, mark, appearance.color(ColorRole::Accent));
    }
    canvas.restoreToCount(saved);
  }

  Semantics semantics() const override {
    Semantics semantics{.role = Role::Button, .label = label_, .enabled = enabled()};
    if (kind_ == MenuItem::Kind::Check || kind_ == MenuItem::Kind::Radio) {
      semantics.checked = checked_;
    }
    return semantics;
  }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance&) override {
    return {constraints.maxWidth, kRowHeight};
  }

 private:
  bool trails() const {
    return submenu_ || kind_ == MenuItem::Kind::Check || kind_ == MenuItem::Kind::Radio;
  }
  TextStyle style(const Appearance& appearance) const {
    return textStyle(appearance, TextRole::Body,
                     destructive_ ? ColorRole::Error : ColorRole::TextPrimary);
  }

  std::string label_;
  std::string icon_;
  MenuItem::Kind kind_;
  bool checked_;
  bool destructive_;
  bool submenu_;
  bool indented_;  // the card's rows leave room for symbols
  bool highlighted_ = false;
  interface::Images* images_;
  interface::ImageSlot slot_;
  sk_sp<SkImage> image_;
  mutable TextBlock block_;
};

}  // namespace

std::vector<MenuItem> tidied(std::vector<MenuItem> items) {
  std::vector<MenuItem> kept;
  for (MenuItem& item : items) {
    const bool separator = item.kind == MenuItem::Kind::Separator;
    if (separator && (kept.empty() || kept.back().kind == MenuItem::Kind::Separator)) {
      continue;
    }
    kept.push_back(std::move(item));
  }
  while (!kept.empty() && kept.back().kind == MenuItem::Kind::Separator) {
    kept.pop_back();
  }
  return kept;
}

MenuPosition placeMenu(MenuPlacement placement, const SkRect& room, const SkRect& anchor,
                       const std::optional<SkPoint>& point, SkSize size) {
  const float width = std::min(size.width(), room.width());
  float height = std::min(size.height(), room.height());
  float left = anchor.right() - width;
  float top = anchor.top();
  SkPoint pivot = {anchor.right(), anchor.top()};
  switch (placement) {
    case MenuPlacement::Context: {
      const SkPoint at = point.value_or(SkPoint{anchor.left() + kIndent, anchor.bottom()});
      const bool leftward = at.x() + width > room.right();
      left = leftward ? at.x() - width : at.x();
      // Above the finger, or above what it belongs to, when there is no room below.
      const float upper = point ? at.y() : anchor.top();
      const bool upward = at.y() + height > room.bottom() && upper - height >= room.top();
      top = upward ? upper - height : at.y();
      pivot = {at.x(), upward ? upper : at.y()};
      break;
    }
    case MenuPlacement::Dropdown: {
      const float below = room.bottom() - anchor.bottom();
      const float above = anchor.top() - room.top();
      bool upward = false;
      if (height <= below) {
        top = anchor.bottom();
      } else if (height <= above) {
        top = anchor.top() - height;
        upward = true;
      } else if (std::max(below, above) >= 2 * kRowHeight) {
        upward = above > below;
        height = upward ? above : below;
        top = upward ? anchor.top() - height : anchor.bottom();
      } else {
        top = room.top();
      }
      pivot = {anchor.right(), upward ? anchor.top() : anchor.bottom()};
      break;
    }
    case MenuPlacement::Overflow:
      break;
  }
  left = std::clamp(left, room.left(), std::max(room.right() - width, room.left()));
  top = std::clamp(top, room.top(), std::max(room.bottom() - height, room.top()));
  return {SkRect::MakeXYWH(left, top, width, height), pivot};
}

// A menu or submenu on its way in, in place or on its way out.
class Menus::Card final : public View {
 public:
  Card(Menus& menus, std::size_t level, const std::vector<MenuItem>& items,
       const std::string& title)
      : menus_(menus), level_(level) {
    auto& scroll = emplace<ScrollView>();
    scroll_ = &scroll;
    auto& column = scroll.setContent(
        std::make_unique<Linear>(Axis::Vertical, 0.0F, Insets::symmetric(0, kPadding)));
    const bool indented =
        !title.empty() || std::any_of(items.begin(), items.end(),
                                      [](const MenuItem& item) { return !item.icon.empty(); });
    if (!title.empty()) {
      // The way back, and what the submenu is of.
      Row& back = column.emplace<Row>(MenuItem{.label = title, .icon = "action/back"}, indented,
                                      menus.images_);
      back.setOnClick([&menus] { menus.back(); });
      rows_.push_back(&back);
      column.emplace<Separator>();
      heights_ += kRowHeight + kSeparatorHeight;
      leadsBack_ = true;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (items[i].kind == MenuItem::Kind::Separator) {
        column.emplace<Separator>();
        heights_ += kSeparatorHeight;
        continue;
      }
      Row& row = column.emplace<Row>(items[i], indented, menus.images_);
      row.setOnClick([&menus, level, i] { menus.activate(level, i); });
      rows_.push_back(&row);
      indices_.push_back({rows_.size() - 1, i});
      heights_ += kRowHeight;
    }
  }

  // The menu's rect, without the room for its shadow.
  SkRect inner() const { return bounds().makeInset(kShadow, kShadow); }
  std::size_t from = 0;  // the item of the card below that opened it

  SkSize wanted(const Appearance& appearance, float maxWidth) const {
    float width = kMinWidth;
    for (const Row* row : rows_) {
      width = std::max(width, row->wanted(appearance));
    }
    return {std::min({width, kMaxWidth, maxWidth}), heights_ + 2 * kPadding};
  }

  // Where a row of the item begins, in the card's parent.
  float rowTop(std::size_t item) const {
    for (const auto& [row, index] : indices_) {
      if (index == item) {
        return rows_[row]->originInSurface().y();
      }
    }
    return originInSurface().y();
  }

  void place(const MenuPosition& at) {
    pivot_ = at.pivot;
    arrange(at.rect.makeOutset(kShadow, kShadow), appearance());
    apply();
  }

  void open(const Appearance& appearance) {
    progress_.set(0);
    progress_.to(1, appearance.motion.enter);
    apply();
  }
  void close(const Appearance& appearance) {
    leaving_ = true;
    progress_.to(0, appearance.motion.exit);
    setEnabled(false);
  }
  bool gone() const { return leaving_ && !progress_.running(); }
  void setBeneath(bool beneath) {
    beneath_ = beneath;
    apply();
  }
  bool advance(Time now) {
    const bool more = progress_.advance(now);
    apply();
    return more;
  }

  // Moves the highlight that the keys follow, past what cannot be chosen.
  void move(int step) {
    const int count = static_cast<int>(rows_.size());
    int at = highlighted_ ? static_cast<int>(*highlighted_) : (step > 0 ? -1 : count);
    for (int tried = 0; tried < count; ++tried) {
      at = (at + step + count) % count;
      if (rows_[static_cast<std::size_t>(at)]->enabled()) {
        highlight(static_cast<std::size_t>(at));
        return;
      }
    }
  }
  // The item highlighted; nothing for the row that leads back.
  std::optional<std::size_t> highlightedItem() const {
    for (const auto& [row, index] : indices_) {
      if (highlighted_ == row) {
        return index;
      }
    }
    return std::nullopt;
  }
  // The first row, of a submenu, leads back to the menu.
  bool highlightedLeadsBack() const { return leadsBack_ && highlighted_ == std::size_t{0}; }

  bool hits(SkPoint point) const override {
    return localBounds().makeInset(kShadow, kShadow).contains(point.x(), point.y());
  }
  EventResult handle(const TouchEvent& event) override {
    if (event.phase == TouchPhase::Down) {
      menus_.popTo(level_);
    }
    return EventResult::Handled;
  }
  void paint(SkCanvas& canvas, const Appearance& appearance) const override {
    const SkRect card = localBounds().makeInset(kShadow, kShadow);
    SkPaint shadow;
    shadow.setAntiAlias(true);
    shadow.setColor(SK_ColorBLACK);
    shadow.setAlphaf(kShadowAlpha);
    shadow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, kShadowBlur));
    canvas.drawPath(continuousRect(card.makeOffset(0, kShadowDrop), kRadius), shadow);
    fillRect(canvas, card, kRadius, appearance.color(ColorRole::SurfaceRaised));
    strokeRect(canvas, card.makeInset(0.5F, 0.5F), kRadius, appearance.color(ColorRole::Separator),
               1);
  }

 protected:
  void layoutChildren(const Appearance& appearance) override {
    scroll_->measure({size().width() - 2 * kShadow, size().height() - 2 * kShadow}, appearance);
    scroll_->arrange(localBounds().makeInset(kShadow, kShadow), appearance);
  }

 private:
  void highlight(std::size_t row) {
    highlighted_ = row;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->setHighlighted(i == row);
    }
    // Kept in sight as the keys move through a long menu.
    const float top = rows_[row]->originInSurface().y() - scroll_->originInSurface().y() +
                      scroll_->scrollOffset();
    if (top < scroll_->scrollOffset()) {
      scroll_->scrollTo(top, false);
    } else if (top + kRowHeight > scroll_->scrollOffset() + scroll_->size().height()) {
      scroll_->scrollTo(top + kRowHeight - scroll_->size().height(), false);
    }
  }

  void apply() {
    const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
    setOpacity(p * (beneath_ ? kBeneath : 1.0F));
    const float scale = leaving_ ? 1.0F : kFrom + (1 - kFrom) * p;
    setScale(scale);
    const SkPoint centre = {bounds().centerX(), bounds().centerY()};
    setOffset((pivot_ - centre) * (1 - scale));
  }

  Menus& menus_;
  std::size_t level_;
  ScrollView* scroll_ = nullptr;
  std::vector<Row*> rows_;
  bool leadsBack_ = false;
  std::vector<std::pair<std::size_t, std::size_t>> indices_;  // row and item
  std::optional<std::size_t> highlighted_;
  float heights_ = 0;
  SkPoint pivot_ = {0, 0};
  Animator progress_{0, 0.002F};
  bool leaving_ = false;
  bool beneath_ = false;
};

Menus::Menus() { setVisible(false); }

Menus::~Menus() = default;

void Menus::show(MenuRequest request) {
  if (open_ && !request.key.empty() && request.key == request_.key) {
    return;
  }
  request.items = tidied(std::move(request.items));
  if (request.items.empty()) {
    return;
  }
  View* previous = previous_;
  if (!open_) {
    previous = host() ? host()->focused() : nullptr;
  }
  close(true);
  previous_ = previous;
  request_ = std::move(request);
  open_ = true;
  setVisible(true);
  open(request_.items, {});
  place();
  if (!open_) {
    return;  // what it belongs to has gone already
  }
  levels_.back().card->open(appearance());
  if (ViewHost* target = host()) {
    target->focus(this);
  }
  animate();
  invalidate();
  if (changed_) {
    changed_();
  }
}

void Menus::open(std::vector<MenuItem> items, const std::string& title) {
  // The items stay where they are while the card points into them.
  levels_.push_back({.card = nullptr, .items = std::move(items)});
  levels_.back().card = &emplace<Card>(*this, levels_.size() - 1, levels_.back().items, title);
}

std::optional<SkRect> Menus::anchorNow() const {
  if (!request_.anchor) {
    return std::nullopt;
  }
  std::optional<SkRect> anchor = request_.anchor();
  if (anchor) {
    const SkPoint origin = originInSurface();
    anchor->offset(-origin.x(), -origin.y());
  }
  return anchor;
}

bool Menus::ownerGone() const { return request_.owner && request_.owner->expired(); }

void Menus::place() {
  if (!open_ || levels_.empty()) {
    return;
  }
  const std::optional<SkRect> anchor = anchorNow();
  if (!anchor || ownerGone()) {
    close(true);
    return;
  }
  const Appearance& look = appearance();
  const SkRect room =
      SkRect::MakeLTRB(kMargin, topInset_ + kMargin, size().width() - kMargin,
                       std::max(size().height() - bottomInset_ - kMargin, topInset_ + kMargin));
  Card& first = *levels_.front().card;
  SkSize wanted = first.wanted(look, room.width());
  if (request_.placement == MenuPlacement::Dropdown) {
    wanted.fWidth = std::max(wanted.width(), std::min(anchor->width(), kMaxWidth));
  }
  std::optional<SkPoint> point = request_.point;
  if (point) {
    *point -= originInSurface();
  }
  first.place(placeMenu(request_.placement, room, *anchor, point, wanted));
  for (std::size_t i = 1; i < levels_.size(); ++i) {
    const Card& below = *levels_[i - 1].card;
    Card& card = *levels_[i].card;
    const SkSize size = card.wanted(look, room.width());
    const SkRect under = below.inner();
    // Towards the side with more room.
    const bool rightward = room.right() - under.right() >= under.left() - room.left();
    const float x = rightward ? under.left() + kIndent : under.right() - kIndent - size.width();
    const float y = below.rowTop(card.from) - originInSurface().y() - kPadding;
    const SkRect row = SkRect::MakeXYWH(x, y, size.width(), 0);
    card.place(placeMenu(MenuPlacement::Context, room, row, SkPoint{x, y}, size));
  }
}

void Menus::activate(std::size_t level, std::size_t index) {
  if (!open_ || level >= levels_.size() || index >= levels_[level].items.size()) {
    return;
  }
  if (level + 1 < levels_.size()) {
    popTo(level);  // a touch on the menu below only closes what is over it
    return;
  }
  const MenuItem item = levels_[level].items[index];
  if (!item.enabled) {
    return;
  }
  if (!item.submenu.empty()) {
    levels_.back().card->setBeneath(true);
    open(tidied(item.submenu), item.label);
    levels_.back().card->from = index;
    place();
    if (open_) {
      levels_.back().card->open(appearance());
      animate();
    }
    return;
  }
  const bool gone = ownerGone();
  close(true);
  if (!gone && item.activate) {
    item.activate();
  }
}

void Menus::popTo(std::size_t level) {
  if (!open_ || level + 1 >= levels_.size()) {
    return;
  }
  while (levels_.size() > level + 1) {
    Card& card = *levels_.back().card;
    card.close(appearance());
    if (ViewHost* target = host()) {
      target->cancelTouches(card);
    }
    leaving_.push_back(&card);
    levels_.pop_back();
  }
  levels_.back().card->setBeneath(false);
  animate();
}

void Menus::close(bool animated) {
  if (!open_) {
    if (!animated) {
      removeAll();
    }
    return;
  }
  open_ = false;
  ViewHost* target = host();
  if (target) {
    // The focus goes back to where it was before the menu took it.
    if (target->focused() == this) {
      const View* root = this;
      while (root->parent()) {
        root = root->parent();
      }
      target->focus(previous_ && contains(*root, previous_) ? previous_ : nullptr);
    }
    // A finger still on it must not answer whatever comes next.
    for (const Level& level : levels_) {
      target->cancelTouches(*level.card);
    }
  }
  previous_ = nullptr;
  for (const Level& level : levels_) {
    level.card->close(appearance());
    leaving_.push_back(level.card);
  }
  levels_.clear();
  request_ = {};
  if (!animated || !target) {
    removeAll();
  } else {
    animate();
  }
  if (changed_) {
    changed_();
  }
}

bool Menus::back() {
  if (!open_) {
    return false;
  }
  if (levels_.size() > 1) {
    popTo(levels_.size() - 2);
  } else {
    close(true);
  }
  return true;
}

void Menus::removeAll() {
  if (open_) {
    return;
  }
  for (Card* card : std::exchange(leaving_, {})) {
    remove(*card);
  }
  setVisible(false);
}

void Menus::setInsets(float top, float bottom) {
  if (top != topInset_ || bottom != bottomInset_) {
    topInset_ = top;
    bottomInset_ = bottom;
    requestLayout();
  }
}

EventResult Menus::handle(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    // Outside every card: the menu goes, and the touch does nothing else.
    close(true);
  }
  return EventResult::Handled;
}

bool Menus::contextRequested(SkPoint point) {
  if (!open_) {
    return false;
  }
  const bool on = std::any_of(levels_.begin(), levels_.end(), [point](const Level& level) {
    return level.card->inner().contains(point.x(), point.y());
  });
  if (!on) {
    close(true);
  }
  return true;
}

bool Menus::handleKey(const KeyEvent& event) {
  if (!open_) {
    return false;
  }
  if (!event.pressed) {
    return true;
  }
  Card& card = *levels_.back().card;
  const std::size_t top = levels_.size() - 1;
  switch (event.keysym) {
    case XKB_KEY_Down:
    case XKB_KEY_Tab:
      card.move(1);
      break;
    case XKB_KEY_Up:
    case XKB_KEY_ISO_Left_Tab:
      card.move(-1);
      break;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
    case XKB_KEY_space:
      if (card.highlightedLeadsBack()) {
        back();
      } else if (const std::optional<std::size_t> item = card.highlightedItem()) {
        activate(top, *item);
      }
      break;
    case XKB_KEY_Right:
      if (const std::optional<std::size_t> item = card.highlightedItem();
          item && !levels_.back().items[*item].submenu.empty()) {
        activate(top, *item);
        if (open_) {
          levels_.back().card->move(1);
        }
      }
      break;
    case XKB_KEY_Left:
      if (top > 0) {
        back();
      }
      break;
    case XKB_KEY_Escape:
    case XKB_KEY_XF86Back:
    case XKB_KEY_Menu:
      back();
      break;
    default:
      break;
  }
  // While a menu is open the keys are its own.
  return true;
}

bool Menus::onFrame(Time now) {
  bool moving = false;
  for (const Level& level : levels_) {
    moving = level.card->advance(now) || moving;
  }
  for (std::size_t i = 0; i < leaving_.size();) {
    Card& card = *leaving_[i];
    moving = card.advance(now) || moving;
    if (card.gone()) {
      leaving_.erase(leaving_.begin() + static_cast<std::ptrdiff_t>(i));
      remove(card);
      continue;
    }
    ++i;
  }
  invalidate();
  if (!open_ && leaving_.empty() && visible()) {
    setVisible(false);
    if (changed_) {
      changed_();
    }
  }
  return moving;
}

void Menus::layoutChildren(const Appearance&) {
  // Leaving cards stay where they are.
  place();
}

}  // namespace veyrune::toolkit

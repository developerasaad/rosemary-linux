// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Components/FileList.h"

#include <glib.h>

#include <algorithm>
#include <utility>

#include "Foundation/Handle.h"
#include "Interface/Components/Icon.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkCanvas.h"

namespace veyrune::files {
namespace {

constexpr float kSide = 16;
constexpr float kListIcon = 40;
constexpr float kGridIcon = 56;
constexpr float kMark = 22;
constexpr float kEmblem = 18;
constexpr float kRadius = 16;
constexpr float kSelectedAlpha = 0.18F;
constexpr float kPressedAlpha = 0.08F;
constexpr float kHeldAlpha = 0.16F;
constexpr float kTargetAlpha = 0.28F;
constexpr float kPendingCut = 0.45F;
constexpr std::size_t kShaped = 256;

std::string dated(std::int64_t seconds) {
  const foundation::Handle<GDateTime, g_date_time_unref> when(
      g_date_time_new_from_unix_local(seconds));
  if (!when) {
    return {};
  }
  const foundation::GCharPtr text(g_date_time_format(when.get(), "%-e %b %Y"));
  return text ? std::string(text.get()) : std::string();
}

std::string describe(const services::FileEntry& entry) {
  return entry.folder ? dated(entry.modified)
                      : services::formattedSize(entry.size) + " \u00B7 " + dated(entry.modified);
}

}  // namespace

FileList::FileList(interface::Images& images, Thumbnails& thumbnails, Callbacks callbacks)
    : images_(images),
      thumbnails_(thumbnails),
      callbacks_(std::move(callbacks)),
      subtitle_(describe) {}

void FileList::setEntries(std::vector<services::FileEntry> entries, bool grid) {
  if (entries == entries_ && grid == grid_) {
    return;
  }
  // A finger on a row that moved does not open what took its place.
  release();
  // What an item showed stays until the image of its new kind arrives.
  for (const services::FileEntry& entry : entries) {
    const std::string key = iconKey(entry);
    if (icons_.contains(key)) {
      continue;
    }
    if (const std::optional<std::size_t> before = indexOf(entry.uri)) {
      if (sk_sp<SkImage> image = iconOf(*before)) {
        icons_.emplace(key, std::move(image));
      }
    }
  }
  entries_ = std::move(entries);
  grid_ = grid;
  blocks_.clear();
  loadIcons();
  requestLayout();
  invalidate();
}

void FileList::setSelection(std::set<std::string> selected, bool selecting) {
  if (selected != selected_ || selecting != selecting_) {
    selected_ = std::move(selected);
    selecting_ = selecting;
    invalidate();
  }
}

void FileList::setCut(std::set<std::string> cut) {
  if (cut != cut_) {
    cut_ = std::move(cut);
    invalidate();
  }
}

void FileList::setSubtitle(std::function<std::string(const services::FileEntry&)> subtitle) {
  subtitle_ = subtitle ? std::move(subtitle) : describe;
  blocks_.clear();
  invalidate();
}

void FileList::setPreviews(bool previews) {
  if (previews != previews_) {
    previews_ = previews;
    invalidate();
  }
}

std::optional<std::size_t> FileList::indexOf(const std::string& uri) const {
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].uri == uri) {
      return i;
    }
  }
  return std::nullopt;
}

std::optional<SkRect> FileList::itemRect(const std::string& uri) const {
  const std::optional<std::size_t> index = indexOf(uri);
  if (!index) {
    return std::nullopt;
  }
  return bounds(*index).makeOffset(originInSurface().x(), originInSurface().y());
}

std::optional<std::size_t> FileList::itemAt(SkPoint surface) const {
  return at(surface - originInSurface());
}

SkRect FileList::label(std::size_t index) const {
  const SkRect box = bounds(index);
  if (grid_) {
    const float top = box.top() + 10 + kGridIcon + 4;
    return SkRect::MakeXYWH(box.left() + 6, top, std::max(box.width() - 12, 0.0F), 40);
  }
  const float left = box.left() + 2 * kSide + kListIcon;
  const float right = box.right() - kSide - (selecting_ ? kMark + 8 : 0);
  return SkRect::MakeLTRB(left, box.top() + 8, right, box.top() + 32);
}

std::optional<SkRect> FileList::nameRect(const std::string& uri) const {
  const std::optional<std::size_t> index = indexOf(uri);
  if (!index) {
    return std::nullopt;
  }
  return label(*index).makeOffset(originInSurface().x(), originInSurface().y());
}

sk_sp<SkImage> FileList::iconOf(std::size_t index) const {
  if (index >= entries_.size()) {
    return nullptr;
  }
  const auto found = icons_.find(iconKey(entries_[index]));
  return found == icons_.end() ? nullptr : found->second;
}

void FileList::setDropTarget(std::string uri) {
  if (uri != dropTarget_) {
    dropTarget_ = std::move(uri);
    invalidate();
  }
}

void FileList::setDragged(std::set<std::string> dragged) {
  if (dragged != dragged_) {
    dragged_ = std::move(dragged);
    invalidate();
  }
}

void FileList::setEditing(std::string uri) {
  if (uri != editing_) {
    editing_ = std::move(uri);
    invalidate();
  }
}

std::string FileList::iconKey(const services::FileEntry& entry) {
  std::string key;
  for (const std::string& name : entry.icons) {
    key += name + ' ';
  }
  return key;
}

void FileList::loadIcons() {
  if (!host()) {
    return;
  }
  const float size = grid_ ? kGridIcon : kListIcon;
  for (const services::FileEntry& entry : entries_) {
    const std::string key = iconKey(entry);
    images_.file(slots_[key], entry.icons, size, appearance().dark,
                 [this, key](sk_sp<SkImage> image) {
                   if (icons_[key] != image) {
                     icons_[key] = std::move(image);
                     invalidate();
                   }
                 });
  }
  if (std::any_of(entries_.begin(), entries_.end(),
                  [](const services::FileEntry& each) { return each.link; })) {
    images_.packaged(linkSlot_, "emblem/symlink", kEmblem, appearance().dark,
                     [this](sk_sp<SkImage> image) {
                       if (link_ != image) {
                         link_ = std::move(image);
                         invalidate();
                       }
                     });
  }
}

void FileList::appearanceChanged() {
  blocks_.clear();
  loadIcons();
}

int FileList::columns() const {
  return grid_ ? std::max(static_cast<int>(width_ / kCellWidth), 1) : 1;
}

SkSize FileList::onMeasure(const toolkit::Constraints& constraints, const toolkit::Appearance&) {
  width_ = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 360;
  const auto count = static_cast<int>(entries_.size());
  const int across = columns();
  const int rows = (count + across - 1) / across;
  return {width_, static_cast<float>(rows) * (grid_ ? kCellHeight : kRowHeight)};
}

SkRect FileList::bounds(std::size_t index) const {
  const auto across = static_cast<std::size_t>(columns());
  const float width = size().width() / static_cast<float>(across);
  const float height = grid_ ? kCellHeight : kRowHeight;
  const std::size_t row = index / across;
  const std::size_t column = index % across;
  return SkRect::MakeXYWH(static_cast<float>(column) * width, static_cast<float>(row) * height,
                          width, height);
}

std::optional<std::size_t> FileList::at(SkPoint point) const {
  if (point.x() < 0 || point.y() < 0 || point.x() >= size().width()) {
    return std::nullopt;
  }
  const int across = columns();
  const float width = size().width() / static_cast<float>(across);
  const auto column = static_cast<std::size_t>(point.x() / width);
  const auto row = static_cast<std::size_t>(point.y() / (grid_ ? kCellHeight : kRowHeight));
  const std::size_t index = row * static_cast<std::size_t>(across) + column;
  return index < entries_.size() ? std::optional(index) : std::nullopt;
}

void FileList::release() {
  touch_.reset();
  holdTimer_.reset();
  hold_.reset();
  if (highlight_.target() != 0) {
    highlight_.to(0, appearance().motion.snappy);
    animate();
  }
}

toolkit::EventResult FileList::handle(const toolkit::TouchEvent& event) {
  using Phase = toolkit::TouchPhase;
  using Outcome = toolkit::HoldRecognizer::Outcome;
  const bool mouse = event.id == toolkit::kPointerId;
  if (event.phase == Phase::Down) {
    const std::optional<std::size_t> index = at(event.position);
    if (!index || touch_) {
      return toolkit::EventResult::Ignored;
    }
    touch_ = event.id;
    pressed_ = *index;
    highlight_.set(0);
    highlight_.to(1, appearance().motion.snappy);
    animate();
    hold_.press(event);
    if (!mouse) {
      holdTimer_ = after(toolkit::HoldRecognizer::kHold, [this] {
        holdTimer_.reset();
        if (hold_.hold()) {
          // Nothing above scrolls what is held.
          if (toolkit::ViewHost* target = host()) {
            target->claimTouches(*this);
          }
          invalidate();
        }
      });
    }
    // A mouse drags at once, so the list is not scrolled instead.
    return mouse ? toolkit::EventResult::Captured : toolkit::EventResult::Handled;
  }
  if (touch_ != event.id) {
    return toolkit::EventResult::Handled;
  }
  const bool held = hold_.held();
  const SkPoint start = hold_.start();
  if (hold_.follows(event.id)) {
    const Outcome outcome = hold_.handle(event);
    if (!hold_.follows(event.id)) {
      holdTimer_.reset();
    }
    if (outcome == Outcome::Drag) {
      const std::size_t dragged = pressed_;
      release();
      // Last, as it may change the tree.
      if (const auto drag = callbacks_.drag; drag && dragged < entries_.size()) {
        drag(dragged, event.id);
      }
      return toolkit::EventResult::Captured;
    }
    if (outcome == Outcome::Menu) {
      const std::size_t chosen = pressed_;
      const SkPoint point = originInSurface() + start;
      release();
      if (const auto menu = callbacks_.menu; menu && chosen < entries_.size()) {
        menu(chosen, point);
      }
      return toolkit::EventResult::Handled;
    }
  }
  if (event.phase == Phase::Motion) {
    if (!held && SkPoint::Distance(start, event.position) > toolkit::HoldRecognizer::kSlop) {
      release();
    }
    return held ? toolkit::EventResult::Captured : toolkit::EventResult::Handled;
  }
  const std::size_t tapped = pressed_;
  const bool tap = event.phase == Phase::Up && !held && at(event.position) == tapped;
  release();
  if (tap) {
    // Last, because it may replace the list.
    if (const auto callback = callbacks_.tap) {
      callback(tapped);
    }
  }
  return toolkit::EventResult::Handled;
}

bool FileList::contextRequested(SkPoint point) {
  const std::optional<std::size_t> index = at(point);
  if (!index) {
    return false;
  }
  if (const auto menu = callbacks_.menu) {
    menu(*index, originInSurface() + point);
  }
  return true;
}

bool FileList::onFrame(toolkit::Time now) {
  const bool more = highlight_.running() && highlight_.advance(now);
  if (pressed_ < entries_.size()) {
    invalidate(bounds(pressed_));
  }
  return more;
}

void FileList::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  const SkRect visible = canvas.getLocalClipBounds();
  const float height = grid_ ? kCellHeight : kRowHeight;
  const auto across = static_cast<std::size_t>(columns());
  const auto first = static_cast<std::size_t>(std::max(visible.top(), 0.0F) / height) * across;
  const auto end =
      std::min(entries_.size(),
               (static_cast<std::size_t>(std::max(visible.bottom(), 0.0F) / height) + 1) * across);
  if (blocks_.size() > kShaped) {
    blocks_.clear();
  }
  for (std::size_t i = first; i < end; ++i) {
    const services::FileEntry& entry = entries_[i];
    const SkRect box = bounds(i);
    const bool chosen = selected_.contains(entry.uri);
    if (chosen) {
      toolkit::fillRect(
          canvas, box.makeInset(4, 2), kRadius,
          toolkit::withAlpha(appearance.color(toolkit::ColorRole::Accent), kSelectedAlpha));
    }
    if (i == pressed_ && highlight_.value() > 0) {
      const float alpha = hold_.held() ? kHeldAlpha : kPressedAlpha;
      toolkit::fillRect(canvas, box.makeInset(4, 2), kRadius,
                        toolkit::withAlpha(appearance.color(toolkit::ColorRole::TextPrimary),
                                           alpha * highlight_.value()));
    }
    if (entry.uri == dropTarget_) {
      const SkColor accent = appearance.color(toolkit::ColorRole::Accent);
      toolkit::fillRect(canvas, box.makeInset(4, 2), kRadius,
                        toolkit::withAlpha(accent, kTargetAlpha));
      toolkit::strokeRect(canvas, box.makeInset(4, 2), kRadius, accent, 2);
    }
    const bool edited = entry.uri == editing_;
    const int saved = canvas.save();
    if (cut_.contains(entry.uri) || dragged_.contains(entry.uri)) {
      canvas.saveLayerAlphaf(&box, kPendingCut);
    }
    sk_sp<SkImage> image;
    if (previews_ && !entry.folder && Thumbnails::supports(entry.mime)) {
      image = thumbnails_.get(entry.uri, entry.modified);
    }
    if (!image) {
      if (const auto found = icons_.find(iconKey(entry)); found != icons_.end()) {
        image = found->second;
      }
    }
    auto& [name, detail] = blocks_[i];
    toolkit::TextStyle title =
        toolkit::textStyle(appearance, grid_ ? toolkit::TextRole::Label : toolkit::TextRole::Body,
                           toolkit::ColorRole::TextPrimary);
    if (grid_) {
      const SkRect icon =
          SkRect::MakeXYWH(box.centerX() - kGridIcon / 2, box.top() + 10, kGridIcon, kGridIcon);
      if (image) {
        toolkit::drawImage(canvas, image, icon);
      }
      if (entry.link) {
        toolkit::drawImage(
            canvas, link_,
            SkRect::MakeXYWH(icon.left(), icon.bottom() - kEmblem, kEmblem, kEmblem));
      }
      title.alignment = toolkit::TextAlignment::Center;
      title.maxLines = 2;
      if (!edited) {
        name.set(entry.name, title);
        name.paint(canvas, label(i));
      }
    } else {
      const SkRect icon =
          SkRect::MakeXYWH(box.left() + kSide, box.centerY() - kListIcon / 2, kListIcon, kListIcon);
      if (image) {
        toolkit::drawImage(canvas, image, icon);
      }
      if (entry.link) {
        toolkit::drawImage(
            canvas, link_,
            SkRect::MakeXYWH(icon.left() - 2, icon.bottom() - kEmblem + 2, kEmblem, kEmblem));
      }
      const float left = icon.right() + kSide;
      const float right = box.right() - kSide - (selecting_ ? kMark + 8 : 0);
      if (!edited) {
        name.set(entry.name, title);
        name.paint(canvas, label(i));
        detail.set(subtitle_(entry), toolkit::textStyle(appearance, toolkit::TextRole::Label,
                                                        toolkit::ColorRole::TextSecondary));
        detail.paint(canvas, SkRect::MakeLTRB(left, box.top() + 32, right, box.bottom() - 6));
      }
    }
    if (selecting_) {
      const SkRect mark =
          grid_ ? SkRect::MakeXYWH(box.right() - kMark - 10, box.top() + 6, kMark, kMark)
                : SkRect::MakeXYWH(box.right() - kSide - kMark, box.centerY() - kMark / 2, kMark,
                                   kMark);
      if (chosen) {
        toolkit::fillRect(canvas, mark, kMark / 2, appearance.color(toolkit::ColorRole::Accent));
        toolkit::drawGlyph(canvas, toolkit::Glyph::Check, mark,
                           appearance.color(toolkit::ColorRole::OnAccent));
      } else {
        toolkit::strokeRect(canvas, mark.makeInset(1, 1), kMark / 2,
                            appearance.color(toolkit::ColorRole::Separator), 2);
      }
    }
    canvas.restoreToCount(saved);
  }
}

}  // namespace veyrune::files

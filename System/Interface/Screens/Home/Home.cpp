// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Screens/Home/Home.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {

namespace {

constexpr float kPadding = 12;

std::unique_ptr<toolkit::Grid> screenGrid() {
  return std::make_unique<toolkit::Grid>(Home::kColumns, Home::kRowHeight, 0.0F,
                                         toolkit::Insets::all(kPadding));
}

}  // namespace

Home::Home(Context& context, float topInset, float bottomInset,
           std::function<void(const std::string&)> open)
    : context_(context), topInset_(topInset), bottomInset_(bottomInset), open_(std::move(open)) {
  carousel_ = &emplace<toolkit::Carousel>();
  dots_ = &emplace<toolkit::ScreenIndicator>();
  carousel_->setOnScreenChanged([this](int shown) {
    dots_->setScreens(shown, carousel_->screenCount());
    changed();
  });
  subscription_ = context_.applications.changed().connect([this] { refresh(); });
  refresh();
}

void Home::refresh() {
  std::vector<Entry> entries;
  if (const auto& installed = context_.applications.entries()) {
    for (const services::ApplicationEntry& entry : *installed) {
      entries.push_back({entry.id, entry.name, entry.iconName, entry.startupClass});
    }
  }
  if (entries != entries_) {
    entries_ = std::move(entries);
  }
  outdated_ = true;
  requestLayout();
}

std::vector<Home::Tile> Home::tiles() const {
  std::vector<Tile> found;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    const Entry& entry = entries_[i];
    Tile tile{
        .id = entry.id, .name = entry.name, .startupClass = entry.startupClass, .icon = nullptr};
    if (const auto image = images_.find(entry.id); image != images_.end()) {
      tile.icon = image->second;
    }
    const auto button = tiles_.find(entry.id);
    if (button != tiles_.end() && capacity_ > 0 &&
        static_cast<int>(i) / capacity_ == carousel_->screen()) {
      const SkPoint origin = button->second->originInSurface();
      tile.area = button->second->iconArea(appearance()).makeOffset(origin.x(), origin.y()).round();
    }
    found.push_back(std::move(tile));
  }
  return found;
}

void Home::setIconHidden(const std::string& name, bool hidden) {
  if (hidden) {
    hidden_.insert(name);
  } else {
    hidden_.erase(name);
  }
  for (const Entry& entry : entries_) {
    if (const auto found = tiles_.find(entry.id); found != tiles_.end()) {
      found->second->setIconShown(!this->hidden(entry));
    }
  }
}

bool Home::hidden(const Entry& entry) const {
  const std::string_view id(entry.id);
  const std::string name(id.ends_with(".desktop") ? id.substr(0, id.size() - 8) : id);
  return hidden_.contains(name) || hidden_.contains(entry.startupClass);
}

void Home::changed() {
  if (tilesChanged_) {
    tilesChanged_();
  }
}

void Home::layoutChildren(const toolkit::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height() - bottomInset_;
  const SkRect area = SkRect::MakeLTRB(0, topInset_ + 8, width, std::max(height - 32, topInset_));
  carousel_->arrange(area, appearance);
  const SkSize dots = dots_->measure({width, 16}, appearance);
  dots_->arrange(SkRect::MakeXYWH((width - dots.width()) / 2, height - 24, dots.width(), 16),
                 appearance);
  // How many tiles fit depends on the height that the grid got.
  const int capacity = std::max(screenGrid()->capacity(carousel_->size()), kColumns);
  if (capacity != capacity_ || outdated_) {
    capacity_ = capacity;
    outdated_ = false;
    rebuild();
    carousel_->arrange(area, appearance);
    changed();
  }
}

void Home::rebuild() {
  tiles_.clear();
  icons_.clear();
  carousel_->clearChildren();
  toolkit::Grid* grid = nullptr;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (i % static_cast<std::size_t>(capacity_) == 0) {
      grid = &carousel_->addScreen(screenGrid());
    }
    const Entry& entry = entries_[i];
    toolkit::Button& button =
        grid->emplace<toolkit::Button>(entry.name, toolkit::ButtonStyle::Tile);
    button.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    button.setOnClick([this, id = entry.id] {
      const auto open = open_;
      open(id);
    });
    // Its last image until the one asked for arrives, so that nothing blinks.
    if (const auto known = images_.find(entry.id); known != images_.end()) {
      button.setIcon(known->second);
    }
    button.setIconShown(!hidden(entry));
    tiles_[entry.id] = &button;
    context_.images.application(icons_[entry.id], entry.icon, appearance().metrics.iconApplication,
                                appearance().dark, [this, id = entry.id](sk_sp<SkImage> image) {
                                  if (const auto found = tiles_.find(id); found != tiles_.end()) {
                                    images_[id] = image;
                                    found->second->setIcon(std::move(image));
                                    changed();
                                  }
                                });
  }
  carousel_->setScreen(std::min(carousel_->screen(), std::max(carousel_->screenCount() - 1, 0)),
                       false);
  dots_->setScreens(carousel_->screen(), carousel_->screenCount());
}

}  // namespace veyrune::interface

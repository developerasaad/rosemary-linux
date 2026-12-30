// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/ControlCenter.h"

#include <algorithm>
#include <chrono>
#include <memory>

#include "Interface/Appearance.h"
#include "Interface/Layouts.h"
#include "include/core/SkRect.h"

namespace veyrune::shell {
namespace {

constexpr float kSpacing = 12;
constexpr float kPadding = 16;
constexpr float kTileHeight = 72;
constexpr float kMessageHeight = 36;
// A release faster than this decides the direction by itself.
constexpr float kFling = 500;

}  // namespace

ControlCenter::ControlCenter() : ui::DragView(ui::Axis::Vertical) {
  const ui::Metrics metrics;
  scrim_ = &emplace<ui::Panel>(ui::ColorRole::Scrim);
  scrim_->setOnTap([this] { close(); });
  panel_ = &emplace<ui::Panel>(ui::ColorRole::Surface, metrics.radiusLarge,
                               ui::Insets::all(kPadding));
  auto& column = panel_->emplace<ui::Linear>(ui::Axis::Vertical, kSpacing);
  auto& tiles = column.emplace<ui::Grid>(2, kTileHeight, kSpacing);
  const std::array<const char*, 3> names = {"Wi-Fi", "Bluetooth", "Keyboard"};
  for (std::size_t i = 0; i < toggles_.size(); ++i) {
    toggles_[i] = &tiles.emplace<ui::ToggleTile>(names[i]);
    toggles_[i]->setVisible(false);
    toggles_[i]->setOnToggle([this, id = static_cast<ToggleId>(i)](bool on) {
      if (toggled_) {
        toggled_(id, on);
      }
    });
  }
  const std::array<const char*, 2> labels = {"Brightness", "Volume"};
  for (std::size_t i = 0; i < sliders_.size(); ++i) {
    sliders_[i] = &column.emplace<ui::Slider>(labels[i]);
    sliders_[i]->setVisible(false);
    sliders_[i]->setOnChange([this, id = static_cast<SliderId>(i)](float value) {
      if (slid_) {
        slid_(id, value);
      }
    });
    sliders_[i]->setOnRelease([this] {
      if (slideEnded_) {
        slideEnded_();
      }
    });
  }
  heading_ = &column.emplace<ui::Label>("Wi-Fi networks", ui::TextRole::Caption,
                                        ui::ColorRole::TextSecondary);
  note_ = &column.emplace<ui::Label>("", ui::TextRole::Label, ui::ColorRole::TextSecondary);
  note_->setVisible(false);
  list_ = &column.emplace<ui::List>();
  list_->setFlex(1);
  message_ = &column.emplace<ui::Label>("", ui::TextRole::Label, ui::ColorRole::Accent);
  message_->setMaxLines(2);
  message_->setPreferredSize({0, kMessageHeight});
  auto& row = column.emplace<ui::Linear>(ui::Axis::Horizontal, kSpacing);
  const std::array<const char*, 3> actions = {"Lock", "Restart", "Power off"};
  for (std::size_t i = 0; i < actions_.size(); ++i) {
    actions_[i] = &row.emplace<ui::Button>("", ui::ButtonStyle::Tonal);
    actions_[i]->setAccessibleName(actions[i]);
    actions_[i]->setFlex(1);
    actions_[i]->setOnClick([this, id = static_cast<ActionId>(i)] {
      if (action_) {
        action_(id);
      }
    });
  }
}

void ControlCenter::setToggle(ToggleId id, const std::optional<Toggle>& toggle) {
  ui::ToggleTile& tile = *toggles_.at(id);
  tile.setVisible(toggle.has_value());
  if (toggle) {
    tile.setChecked(toggle->on);
    tile.setSubtitle(toggle->subtitle);
    tile.setEnabled(toggle->enabled);
  }
}

void ControlCenter::setToggleIcon(ToggleId id, sk_sp<SkImage> icon) {
  toggles_.at(id)->setIcon(std::move(icon));
}

void ControlCenter::setSlider(SliderId id, std::optional<float> value, bool enabled) {
  ui::Slider& slider = *sliders_.at(id);
  slider.setVisible(value.has_value());
  slider.setEnabled(enabled);
  if (value) {
    slider.setValue(*value);
  }
}

void ControlCenter::setSliderIcon(SliderId id, sk_sp<SkImage> icon) {
  sliders_.at(id)->setIcon(std::move(icon));
}

void ControlCenter::setNetworks(std::vector<NetworkRow> networks, const std::string& note,
                                bool shown) {
  heading_->setVisible(shown);
  list_->setVisible(shown);
  note_->setVisible(shown && !note.empty());
  note_->setText(note);
  if (networks == networks_) {
    return;
  }
  // Rows keep their place while only their strength changes, so that a finger
  // on one is not let go by a new scan.
  const auto connected = [](const std::vector<NetworkRow>& list) {
    const auto found =
        std::find_if(list.begin(), list.end(), [](const NetworkRow& row) { return row.active; });
    return found == list.end() ? std::string() : found->ssid;
  };
  const bool same =
      networks.size() == networks_.size() && connected(networks) == connected(networks_) &&
      std::all_of(networks.begin(), networks.end(),
                  [this](const NetworkRow& row) { return rows_.contains(row.ssid); });
  networks_ = std::move(networks);
  if (!same) {
    rebuildNetworks();
    return;
  }
  for (const NetworkRow& network : networks_) {
    fillRow(*rows_.at(network.ssid), network);
  }
}

void ControlCenter::setNetworkIcons(NetworkIcons icons) {
  if (icons.low == networkIcons_.low && icons.medium == networkIcons_.medium &&
      icons.full == networkIcons_.full && icons.secured == networkIcons_.secured) {
    return;
  }
  networkIcons_ = std::move(icons);
  for (const NetworkRow& network : networks_) {
    fillRow(*rows_.at(network.ssid), network);
  }
}

void ControlCenter::fillRow(ui::ListRow& row, const NetworkRow& network) const {
  row.setSubtitle(network.subtitle);
  row.setSelected(network.active);
  row.setIcon(network.signal == "full"     ? networkIcons_.full
              : network.signal == "medium" ? networkIcons_.medium
                                           : networkIcons_.low);
  row.setAccessory(network.secured ? networkIcons_.secured : nullptr);
}

void ControlCenter::rebuildNetworks() {
  rows_.clear();
  list_->clearRows();
  for (const NetworkRow& network : networks_) {
    ui::ListRow& row = list_->addRow(std::make_unique<ui::ListRow>(network.name));
    fillRow(row, network);
    row.setOnClick([this, ssid = network.ssid] {
      if (network_) {
        network_(ssid);
      }
    });
    rows_[network.ssid] = &row;
  }
}

ui::ListRow* ControlCenter::networkRow(const std::string& ssid) const {
  const auto found = rows_.find(ssid);
  return found == rows_.end() ? nullptr : found->second;
}

void ControlCenter::setActionEnabled(ActionId id, bool enabled) {
  actions_.at(id)->setEnabled(enabled);
}

void ControlCenter::setActionIcon(ActionId id, sk_sp<SkImage> icon) {
  actions_.at(id)->setIcon(std::move(icon));
}

void ControlCenter::showMessage(std::string message) { message_->setText(std::move(message)); }

void ControlCenter::pull(float edge) {
  pending_.reset();
  closeTask_.reset();
  opening_ = false;
  const float limit = height();
  position_.set(limit > 0 ? std::clamp(edge, 0.0F, limit) : std::max(edge, 0.0F));
  apply();
}

void ControlCenter::settle(float velocity) {
  const float limit = height();
  if (limit <= 0) {
    pending_ = velocity;
    return;
  }
  opening_ = velocity > kFling || (velocity >= -kFling && position_.value() > limit / 3);
  release(opening_ ? limit : 0, velocity, appearance().motion.standard);
}

void ControlCenter::open() {
  if (height() <= 0) {
    pending_ = kFling * 2;
    return;
  }
  opening_ = true;
  release(height(), 0, appearance().motion.standard);
}

void ControlCenter::close() {
  pending_.reset();
  opening_ = false;
  release(0, position_.velocity(), appearance().motion.standard);
}

void ControlCenter::reset() {
  pending_.reset();
  closeTask_.reset();
  opening_ = false;
  position_.set(0);
  apply();
}

void ControlCenter::dragged(float translation) {
  position_.set(std::clamp(start_ + translation, 0.0F, height()));
}

void ControlCenter::arrived() {
  if (!opening_) {
    // Outside the walk over the views, so that the owner may hide the surface.
    closeTask_ = after(std::chrono::milliseconds(0), [this] {
      if (closed_) {
        closed_();
      }
    });
  }
}

void ControlCenter::apply() {
  const float limit = height();
  panel_->setOffset({0, position_.value() - limit});
  scrim_->setOpacity(limit > 0 ? position_.value() / limit : 0);
}

bool ControlCenter::intercept(const ui::TouchEvent& event) {
  if (event.phase == ui::TouchPhase::Down) {
    // A drag on a list longer than its place scrolls it; elsewhere it moves the
    // panel.
    const SkPoint list = list_->originInSurface() - originInSurface();
    const SkRect area = SkRect::MakeXYWH(list.x(), list.y(), list_->size().width(),
                                         list_->size().height());
    const bool onList = list_->visible() && list_->maxScrollOffset() > 0 &&
                        !position_.running() &&
                        area.contains(event.position.x(), event.position.y());
    listTouch_ = onList ? std::optional<int>(event.id) : std::nullopt;
  }
  if (listTouch_ == event.id) {
    return false;
  }
  return ui::DragView::intercept(event);
}

void ControlCenter::layoutChildren(const ui::Appearance& appearance) {
  const float limit = std::max(size().height() - kBelow, 0.0F);
  scrim_->arrange(localBounds(), appearance);
  panel_->measure({size().width(), limit}, appearance);
  panel_->arrange(SkRect::MakeWH(size().width(), limit), appearance);
  if (pending_) {
    const float velocity = *pending_;
    pending_.reset();
    position_.set(std::min(position_.value(), limit));
    settle(velocity);
  } else if (!position_.running() && (position_.value() > limit || (opening_ && !dragging()))) {
    position_.set(limit);
  }
  apply();
}

}  // namespace veyrune::shell

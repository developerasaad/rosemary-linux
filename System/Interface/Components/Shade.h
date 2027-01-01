// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the status bar pulls down, as on phones: quick settings from its right
// side, notifications from its left. One drawer holds both and shows one of them
// at a time. Its lower edge follows the finger over content that stays where it
// is; pulling from the other side while it is open turns it into the other one.
// How far it is open is one value: the edge, the backdrop, the panel's material,
// the content and the status indicators each follow it in their own way.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Foundation/Animator.h"
#include "Interface/Components/Notifications/NotificationPanel.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/QuickSettings.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

class Drawer;

class Shade final : public toolkit::View {
 public:
  enum class Panel { Controls, Notifications };

  Shade(std::unique_ptr<QuickSettings> controls, std::unique_ptr<NotificationPanel> notifications);

  QuickSettings& controls() { return *controls_; }
  NotificationPanel& notifications() { return *notifications_; }
  // The status indicators, at the top of the drawer.
  void setStatus(std::unique_ptr<toolkit::View> status);
  // While the device is locked, only what needs no unlock is shown.
  void setLocked(bool locked);
  void setDate(const std::string& date);

  Panel panel() const { return panel_; }
  // Shown, or on the way to being shown.
  bool open() const { return progress_.target() > 0; }
  // How far the backdrop behind the shade is dimmed and blurred, from 0 to 1.
  float backdrop() const;
  // Whether the surface holds something below the shade, which the backdrop then
  // blurs, as the lock screen.
  void setBlursBelow(bool blurs) { blursBelow_ = blurs; }
  void show(Panel panel, bool animated = true);
  void close(bool animated = true);

  // A finger pulls from the status bar: translation downwards since it began,
  // and its velocity as it lifts.
  void beginPull(Panel panel);
  void pull(float translation);
  void endPull(float velocity);

  // Called when the shade appears or leaves the screen, and when it starts to
  // open or close.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }

  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool intercept(const toolkit::TouchEvent& event) override;
  bool onFrame(toolkit::Time now) override;
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  void settle(bool open, bool animated, float velocity);
  // Which of the two the drawer holds.
  void choose(Panel panel, bool animated);
  void appear();
  void vanishIfClosed();
  void notify();
  // Watches a finger that may pull the shade.
  void follow(const toolkit::TouchEvent& event);
  // Stops a moving shade under a finger that has just come down; true if this
  // finger holds it.
  bool catchMoving(const toolkit::TouchEvent& event);
  // A caught finger that did not pull leaves: the shade goes on where it went.
  void release(const toolkit::TouchEvent& event);
  // Whether the list of the panel shown has nothing further below.
  bool listAtEnd() const;
  // Where a pull from pullStart_ by the finger's translation puts the shade.
  float valueFor(float translation) const;
  // Places the drawer and the two panels for the animations' values.
  void apply();
  float travel() const;

  Drawer* drawer_ = nullptr;
  toolkit::Panel* sheet_ = nullptr;
  toolkit::View* pages_ = nullptr;
  toolkit::View* status_ = nullptr;
  QuickSettings* controls_ = nullptr;
  NotificationPanel* notifications_ = nullptr;
  Panel panel_ = Panel::Notifications;
  toolkit::Animator progress_{0, 0.002F};
  toolkit::Animator turned_{1, 0.002F};  // how much of panel_ shows
  toolkit::TapRecognizer tap_;
  // The slop of a list, so that the shade, asked first, may claim a drag.
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 8};
  float downAt_ = 0;  // where the watched finger came down
  struct Caught {
    int touch = 0;
    bool opening = false;  // where it was going
  };
  std::optional<Caught> caught_;  // while a finger holds a shade it stopped
  float pullStart_ = 0;
  std::optional<float> pulled_;  // the finger's translation, while it pulls
  bool blursBelow_ = false;
  std::function<void()> changed_;
};

}  // namespace veyrune::interface

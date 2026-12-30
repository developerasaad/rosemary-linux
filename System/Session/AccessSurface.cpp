// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Session/AccessSurface.h"

#include <glib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <array>
#include <chrono>
#include <ctime>
#include <string>
#include <utility>

namespace veyrune::session {
namespace {

std::string format(const std::tm& time, const char* pattern) {
  std::array<char, 64> text{};
  const std::size_t length = std::strftime(text.data(), text.size(), pattern, &time);
  return std::string(text.data(), length);
}

}  // namespace

foundation::Result<std::unique_ptr<AccessSurface>> AccessSurface::create(foundation::MainLoop& loop,
                                                                         graphics::Display& display,
                                                                         bool askUser,
                                                                         Callbacks callbacks) {
  std::unique_ptr<AccessSurface> surface(
      new AccessSurface(loop, std::make_unique<AccessScreen>(askUser), std::move(callbacks)));
  auto power = display.createOutputPower([raw = surface.get()](bool on) {
    const bool changed = on != raw->lit_;
    raw->lit_ = on;
    if (changed) {
      raw->showClock(raw->clockShown_);
    }
    if (raw->callbacks_.powerChanged) {
      raw->callbacks_.powerChanged(on);
    }
  });
  if (!power) {
    return power.error();
  }
  surface->power_ = std::move(power).value();
  return surface;
}

AccessSurface::AccessSurface(foundation::MainLoop& loop, std::unique_ptr<AccessScreen> screen,
                             Callbacks callbacks)
    : loop_(loop),
      callbacks_(std::move(callbacks)),
      screen_(*screen),
      scene_(loop, ui::Appearance::darkGraphite(), std::move(screen)) {
  screen_.focusPassword();
}

void AccessSurface::setLit(bool on) {
  lit_ = on;
  power_->set(on);
  showClock(clockShown_);
}

void AccessSurface::showClock(bool shown) {
  clockShown_ = shown;
  clockTimer_.reset();
  if (clockShown_ && lit_) {
    updateClock();
  }
}

// Now and at each new minute, following changes of the time zone.
void AccessSurface::updateClock() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  tzset();
  std::tm time{};
  localtime_r(&seconds, &time);
  screen_.setTime(format(time, "%H:%M"), format(time, "%A, %e %B"));
  const auto next = std::chrono::seconds(60 - time.tm_sec % 60);
  clockTimer_ = loop_.after(std::chrono::duration_cast<std::chrono::milliseconds>(next),
                            [this] { updateClock(); });
}

void AccessSurface::touch(const ui::TouchEvent& event) {
  if (lit_) {
    scene_.touch(event);
    return;
  }
  // A finger that was down when the display went off is let go.
  ui::TouchEvent cancel = event;
  cancel.phase = ui::TouchPhase::Cancel;
  scene_.touch(cancel);
  if (event.phase == ui::TouchPhase::Down && callbacks_.darkInput) {
    callbacks_.darkInput();
  }
}

void AccessSurface::key(const ui::KeyEvent& event) {
  if (event.keysym == XKB_KEY_XF86PowerOff) {
    if (event.pressed && !event.repeated && callbacks_.powerKey) {
      callbacks_.powerKey();
    }
    return;
  }
  if (lit_) {
    scene_.key(event);
  } else if (event.pressed && callbacks_.darkInput) {
    callbacks_.darkInput();
  }
}

}  // namespace veyrune::session

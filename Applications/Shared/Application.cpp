// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Shared/Application.h"

#include <gio/gio.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <chrono>
#include <utility>

#include "Foundation/Activation.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
namespace veyrune::apps {
namespace {

constexpr auto kMessageTime = std::chrono::seconds(4);
constexpr float kMessageMargin = 24;
// A new theme shows by then, whether or not all of its images are decoded.
constexpr std::chrono::milliseconds kThemeDeadline{200};
// A requested destination comes to the front by then, ready or not.
constexpr std::chrono::milliseconds kPresentDeadline{300};
// A new window, whose splash stands for it meanwhile, waits longer for the first
// answers of the services that it shows.
constexpr std::chrono::milliseconds kFirstDeadline{600};

}  // namespace

Root::Root(foundation::MainLoop& loop) : loop_(loop) {
  content_ = &emplace<toolkit::Overlay>();
  message_ = &emplace<toolkit::Transient>(SkPoint{0, 8});
  auto panel = std::make_unique<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                                toolkit::Insets::symmetric(16, 10));
  messageText_ = &panel->emplace<toolkit::Label>("", toolkit::TextRole::Label);
  messageText_->setMaxLines(3);
  messageText_->setAlignment(toolkit::TextAlignment::Center);
  message_->set(std::move(panel));
  overlays_ = &emplace<toolkit::Overlays>();
}

void Root::showMessage(const std::string& message) {
  if (message.empty()) {
    message_->hide();
    return;
  }
  messageText_->setText(message);
  message_->show();
  requestLayout();
  timer_ = loop_.after(kMessageTime, [this] { message_->hide(); });
}

bool Root::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && (event.keysym == XKB_KEY_Escape || event.keysym == XKB_KEY_XF86Back) &&
      overlays_->back()) {
    return true;
  }
  // Without a focused view the key arrives here first.
  for (const auto& child : content_->children()) {
    if (child->handleKey(event)) {
      return true;
    }
  }
  if (event.pressed && event.keysym == XKB_KEY_XF86Back && backExhausted_) {
    backExhausted_();
    return true;
  }
  return false;
}

void Root::setInsets(const toolkit::Insets& insets) {
  insets_ = insets;
  overlays_->setInsets(insets.top, insets.bottom);
  requestLayout();
}

void Root::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(background_.value_or(appearance.color(toolkit::ColorRole::Background)));
  canvas.drawRect(localBounds(), paint);
}

void Root::layoutChildren(const toolkit::Appearance& appearance) {
  const SkRect safe = insets_.inside(size());
  content_->arrange(edgeToEdge_ ? localBounds() : safe, appearance);
  // The dialogs' scrim covers the whole window.
  overlays_->arrange(localBounds(), appearance);
  const float width = std::max(safe.width() - 2 * kMessageMargin, 0.0F);
  const SkSize wanted = message_->measure({width, 120}, appearance);
  message_->arrange(
      SkRect::MakeXYWH(safe.left() + kMessageMargin,
                       safe.bottom() - wanted.height() - kMessageMargin, width, wanted.height()),
      appearance);
}

Instance::Instance(const std::string& id, Present present)
    : present_(std::move(present)),
      application_(g_application_new(id.c_str(), G_APPLICATION_DEFAULT_FLAGS)) {
  const foundation::GObjectPtr<GSimpleAction> action(
      g_simple_action_new(foundation::kPresentAction, G_VARIANT_TYPE(foundation::kPresentType)));
  g_signal_connect(action.get(), "activate",
                   G_CALLBACK(+[](GSimpleAction*, GVariant* parameter, gpointer self) {
                     const char* destination = nullptr;
                     const char* token = nullptr;
                     g_variant_get(parameter, "(&s&s)", &destination, &token);
                     static_cast<Instance*>(self)->present_(destination, token);
                   }),
                   this);
  g_action_map_add_action(G_ACTION_MAP(application_.get()), G_ACTION(action.get()));
}

foundation::Result<bool> Instance::forward(const std::string& destination) {
  // Taken, so that programs started from here do not use it.
  const char* given = g_getenv("XDG_ACTIVATION_TOKEN");
  const std::string token = given ? given : "";
  g_unsetenv("XDG_ACTIVATION_TOKEN");
  GError* error = nullptr;
  if (!g_application_register(application_.get(), nullptr, &error)) {
    const std::string message = error->message;
    g_error_free(error);
    return foundation::Error{"application", message};
  }
  // GLib registers a non-unique application without an error when there is no
  // session bus.
  if (!g_application_get_dbus_connection(application_.get())) {
    return foundation::Error{"application", "no session bus"};
  }
  if (!g_application_get_is_remote(application_.get())) {
    return false;
  }
  g_action_group_activate_action(
      G_ACTION_GROUP(application_.get()), foundation::kPresentAction,
      g_variant_new(foundation::kPresentType, destination.c_str(), token.c_str()));
  g_dbus_connection_flush_sync(g_application_get_dbus_connection(application_.get()), nullptr,
                               nullptr);
  return true;
}

WindowPresenter::WindowPresenter(foundation::MainLoop& loop, toolkit::Window& window, Root& root,
                                 interface::Images* images, services::SystemTheme& theme)
    : loop_(loop), window_(window), images_(images), theme_(theme) {
  // The window outlives its root view.
  root.setOnBackExhausted([&window] { window.minimize(); });
  // Images are made for the scale, now and as it changes.
  window_.setOnScale([this](float scale) {
    if (images_) {
      images_->setScale(scale);
    }
    window_.scene().root().announceAppearance();
  });
  themed_ = theme_.changed().connect([this] {
    window_.hold(true);
    window_.scene().setAppearance(appearanceFor(theme_.dark()));
    window_.scene().layout();
    themeDeadline_ = loop_.after(kThemeDeadline, [this] { showTheme(); });
    if (!images_) {
      showTheme();
      return;
    }
    images_->whenSettled([this, alive = std::weak_ptr<const bool>(alive_)] {
      if (!alive.expired()) {
        showTheme();
      }
    });
  });
}

void WindowPresenter::showTheme() {
  themeDeadline_.reset();
  if (!presenting_) {
    window_.hold(false);
  }
}

void WindowPresenter::present(const Ready& ready, std::string token) {
  token_ = std::move(token);
  presenting_ = true;
  window_.hold(true);
  const unsigned request = ++request_;
  presentDeadline_ =
      loop_.after(shown_ ? kPresentDeadline : kFirstDeadline, [this, request] { finish(request); });
  window_.whenConfigured([this, request, ready, alive = std::weak_ptr<const bool>(alive_)] {
    if (!alive.expired() && request == request_) {
      prepare(request, ready);
    }
  });
}

void WindowPresenter::prepare(unsigned request, const Ready& ready) {
  // Laid out at the window's size first: what is ready may depend on it, as a
  // terminal's shell starts at its size.
  window_.scene().layout();
  const auto settled = [this, request, alive = std::weak_ptr<const bool>(alive_)] {
    if (alive.expired() || request != request_) {
      return;
    }
    // Laid out again, so that the images that it asks for are waited for.
    window_.scene().layout();
    if (!images_) {
      finish(request);
      return;
    }
    images_->whenSettled([this, request, alive] {
      if (!alive.expired()) {
        finish(request);
      }
    });
  };
  if (ready) {
    ready(settled);
  } else {
    settled();
  }
}

void WindowPresenter::finish(unsigned request) {
  if (!presenting_ || request != request_) {
    return;
  }
  presenting_ = false;
  shown_ = true;
  presentDeadline_.reset();
  themeDeadline_.reset();
  // Committed before the request to come to the front, which follows it.
  window_.flush();
  window_.activate(token_);
}

toolkit::Appearance appearanceFor(bool dark) {
  return dark ? toolkit::Appearance::darkGraphite() : toolkit::Appearance::light();
}

}  // namespace veyrune::apps

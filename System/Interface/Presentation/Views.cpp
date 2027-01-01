// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/Views.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "Graphics/Backdrop.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Screens/Recents/Recents.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::interface {
namespace {

constexpr float kMargin = 8;
// How much smaller the screen is on the way to recents, as Android's.
constexpr float kOverviewShrink = 0.08F;
constexpr float kBehindShrink = 0.08F;
constexpr float kHomeTakesTaps = 0.1F;
// Coming forward from behind a window it moves little, and takes them sooner.
constexpr float kReturningTakesTaps = 0.5F;

}  // namespace

// Behind a passing panel that a tap elsewhere puts away: it takes the touches
// while the panel is shown, and does nothing else with them.
class OverlayRoot::OutsideTap final : public toolkit::View {
 public:
  explicit OutsideTap(toolkit::Transient& panel) : panel_(panel) {}
  bool hits(SkPoint point) const override { return panel_.shown() && View::hits(point); }
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override {
    if (event.phase == toolkit::TouchPhase::Down) {
      panel_.hide();
    }
    return toolkit::EventResult::Handled;
  }
  bool contextRequested(SkPoint) override {
    panel_.hide();
    return true;
  }

 private:
  toolkit::Transient& panel_;
};

ScreenRoot::ScreenRoot() { stack_ = &emplace<toolkit::ScreenStack>(); }

Recents& ScreenRoot::setRecents(std::unique_ptr<Recents> recents) {
  recents_ = &add(std::move(recents));
  recents_->setVisible(false);
  return *recents_;
}
void ScreenRoot::setOverview(float hint, float shown) {
  if (!recents_) {
    return;
  }
  hint_ = hint;
  shown_ = shown;
  recents_->setVisible(shown > 0);
  recents_->setProgress(shown);
  placeHome();
}

void ScreenRoot::setBehind(float behind) {
  if (behind != behind_) {
    behind_ = behind;
    placeHome();
  }
}

void ScreenRoot::placeHome() {
  // Kept laid out, so that home's tiles stay where they were.
  stack_->setScale((1 - kOverviewShrink * std::max(hint_, shown_)) * (1 - kBehindShrink * behind_));
  stack_->setOpacity((1 - shown_) * (1 - behind_));
  // Taps count again once it is all but back, before the last of the way.
  stack_->setEnabled(std::max(hint_, shown_) < kHomeTakesTaps && behind_ < kReturningTakesTaps);
  invalidate();
}
void ScreenRoot::setWallpaper(int wallpaper) {
  if (wallpaper != wallpaper_) {
    wallpaper_ = wallpaper;
    invalidate();
  }
}

void ScreenRoot::setBottomInset(float inset) {
  if (inset != bottomInset_) {
    bottomInset_ = inset;
    requestLayout();
  }
}

void ScreenRoot::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  toolkit::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
  // Behind a window the wallpaper dims as recents does, which takes over there.
  const float dim = behind_ * (1 - shown_);
  if (dim > 0) {
    SkPaint scrim;
    scrim.setColor(appearance.color(toolkit::ColorRole::Scrim));
    scrim.setAlphaf(scrim.getAlphaf() * dim);
    canvas.drawRect(localBounds(), scrim);
  }
}

void ScreenRoot::layoutChildren(const toolkit::Appearance& appearance) {
  stack_->arrange(SkRect::MakeWH(size().width(), std::max(size().height() - bottomInset_, 0.0F)),
                  appearance);
  if (recents_) {
    recents_->arrange(localBounds(), appearance);
  }
  const SkISize now = size().toRound();
  if (now != reported_ && resized_) {
    reported_ = now;
    resized_(now);
  }
}

OverlayRoot::OverlayRoot() {
  // Below the rest: the volume panel, banners and dialogs show over the shade.
  shadeSlot_ = &emplace<toolkit::View>();
  auto volume = std::make_unique<toolkit::Transient>(SkPoint{48, 0});
  emplace<OutsideTap>(*volume);
  volume_ = &add(std::move(volume));
  banner_ = &emplace<toolkit::Transient>(SkPoint{0, -48});
  overlays_ = &emplace<toolkit::Overlays>(2);
  // Each backdrop works on what lies under it: in this surface, the shade and the
  // panels under a dialog, and the dialogs under the power menu.
  const auto below = [this] {
    return blursSurface_ || (shade_ && shade_->visible()) || volume_->visible() ||
           banner_->visible();
  };
  dialogs().setBlursBelow(below);
  power().setBlursBelow([this, below] { return below() || dialogs().visible(); });
  message_ = &emplace<toolkit::Transient>(SkPoint{0, 8});
  auto panel = std::make_unique<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                                toolkit::Insets::symmetric(16, 10));
  messageText_ = &panel->emplace<toolkit::Label>("", toolkit::TextRole::Label);
  messageText_->setMaxLines(3);
  messageText_->setAlignment(toolkit::TextAlignment::Center);
  message_->set(std::move(panel));
}

Shade& OverlayRoot::setShade(std::unique_ptr<Shade> shade) {
  shade_ = &shadeSlot_->add(std::move(shade));
  shade_->setBlursBelow(blursSurface_);
  return *shade_;
}

void OverlayRoot::setMessage(const std::string& message) {
  if (message.empty()) {
    message_->hide();
    return;
  }
  messageText_->setText(message);
  message_->show();
  requestLayout();
}

float OverlayRoot::blurBehind() const {
  const float dialogBackdrop =
      std::max(overlays_->dialogs(0).backdrop(), overlays_->dialogs(1).backdrop());
  const float sigma = std::max(shade_ ? shade_->backdrop() * graphics::kShadeBlurSigma : 0.0F,
                               dialogBackdrop * graphics::kDialogBlurSigma);
  return sigma / graphics::kStrongestBlurSigma;
}

void OverlayRoot::paint(SkCanvas&, const toolkit::Appearance&) const {
  // The presentations dim for themselves; only what lies behind the surface is
  // the compositor's to blur.
  if (!blursSurface_ && backdropDrawn_) {
    backdropDrawn_(blurBehind());
  }
}

bool OverlayRoot::anything() const {
  const auto& layers = *overlays_;
  return (shade_ && shade_->visible()) || volume_->visible() || banner_->visible() ||
         message_->visible() ||
         std::any_of(layers.children().begin(), layers.children().end(),
                     [](const auto& each) { return each->visible(); });
}

bool OverlayRoot::modal() const { return (shade_ && shade_->open()) || overlays_->open(); }

std::optional<std::vector<SkIRect>> OverlayRoot::inputArea() const {
  // A tap anywhere else puts the volume panel away.
  if (modal() || volume_->shown()) {
    return std::nullopt;
  }
  std::vector<SkIRect> area;
  if (banner_->shown()) {
    area.push_back(bannerArea().roundOut());
  }
  return area;
}

void OverlayRoot::setBannerHeight(float height) {
  bannerHeight_ = height;
  requestLayout();
}

void OverlayRoot::setTopInset(float inset) {
  if (inset != topInset_) {
    topInset_ = inset;
    overlays_->menus().setInsets(topInset_, bottomInset_);
  }
}

void OverlayRoot::setBottomInset(float inset) {
  if (inset != bottomInset_) {
    bottomInset_ = inset;
    // Dialogs stay centred on the display, menus keep clear of the status bar.
    overlays_->dialogs(0).setBottomInset(inset);
    overlays_->dialogs(1).setBottomInset(inset);
    overlays_->menus().setInsets(topInset_, bottomInset_);
    requestLayout();
  }
}

SkRect OverlayRoot::volumeArea() const {
  const float width = std::min(size().width() - 2 * kMargin, 260.0F);
  return SkRect::MakeXYWH(size().width() - width - kMargin, StatusBar::kHeight + kMargin, width,
                          104);
}

SkRect OverlayRoot::bannerArea() const {
  return SkRect::MakeXYWH(0, StatusBar::kHeight, size().width(), bannerHeight_);
}

bool OverlayRoot::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape && escape_) {
    escape_();
    return true;
  }
  return false;
}

void OverlayRoot::layoutChildren(const toolkit::Appearance& appearance) {
  const SkRect all = localBounds();
  const float bottom = std::max(size().height() - bottomInset_, 0.0F);
  shadeSlot_->arrange(all, appearance);
  volume_->arrange(volumeArea(), appearance);
  banner_->arrange(bannerArea(), appearance);
  // The dialogs' scrims cover the whole display. The catcher behind the volume
  // panel does too.
  for (const auto& child : children()) {
    if (child.get() != shadeSlot_ && child.get() != volume_ && child.get() != banner_ &&
        child.get() != message_) {
      child->arrange(all, appearance);
    }
  }
  const float width = std::max(size().width() - 48, 0.0F);
  const SkSize message = message_->measure({width, 120}, appearance);
  message_->arrange(SkRect::MakeXYWH(24, bottom - message.height() - 24, width, message.height()),
                    appearance);
  if (arranged_) {
    arranged_();
  }
}

LockRoot::LockRoot(std::unique_ptr<LockScreen> screen) {
  leaving_ = &emplace<toolkit::Transient>(SkPoint{0, -48});
  screen_ = screen.get();
  leaving_->set(std::move(screen));
  leaving_->show(false);
  overlay_ = &emplace<OverlayRoot>();
  overlay_->setBlursSurface(true);
}

void LockRoot::leave(std::function<void()> done) {
  leaving_->setOnHidden(std::move(done));
  leaving_->hide();
}

void LockRoot::stay() {
  leaving_->setOnHidden({});
  leaving_->show(false);
}

bool LockRoot::handleKey(const toolkit::KeyEvent& event) {
  return overlay_->modal() ? overlay_->handleKey(event) : screen_->handleKey(event);
}

KeyboardPanel::KeyboardPanel(std::function<void(const toolkit::KeyEvent&)> typed) {
  slide_ = &emplace<toolkit::Transient>(SkPoint{0, kHeight});
  // Android's keyboard comes on a decelerating path and leaves faster.
  slide_->setMotion(toolkit::Curve::eased(0.28F, 0.05F, 0.7F, 0.1F, 1.0F),
                    toolkit::Curve::timed(0.2F), false);
  auto panel = std::make_unique<toolkit::Panel>(toolkit::ColorRole::Surface);
  keyboard_ = &panel->emplace<toolkit::Keyboard>(std::move(typed),
                                                 toolkit::Keyboard::Options{.shortcuts = true});
  slide_->set(std::move(panel));
}

}  // namespace veyrune::interface

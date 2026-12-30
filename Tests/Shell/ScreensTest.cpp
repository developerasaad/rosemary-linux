// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The shell's screens at the phone's size with Vetrio's icons, between the bars:
// every touch target is large enough, and reference images of them are written
// to VEYRUNE_GALLERY_DIR. Also the images that the views get.
#include <glib.h>
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../Interface/Png.h"
#include "Foundation/MainLoop.h"
#include "Icons/Loader.h"
#include "Icons/Resolver.h"
#include "Interface/Scene.h"
#include "Shell/Banner.h"
#include "Shell/Bars.h"
#include "Shell/ControlCenter.h"
#include "Shell/Home.h"
#include "Shell/Images.h"
#include "Shell/Indicators.h"
#include "Shell/Prompt.h"
#include "Shell/Switcher.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"

namespace veyrune::shell {
namespace {

using namespace std::chrono_literals;

constexpr float kScale = 2.75F;
constexpr int kWidth = 393;
constexpr int kHeight = 873;
constexpr int kTop = static_cast<int>(StatusBar::kHeight);
constexpr int kBottom = static_cast<int>(GestureBar::kHeight);
constexpr SkISize kScreen = {kWidth, kHeight - kTop - kBottom};

icons::Resolver openResolver() {
  icons::IconPaths paths;
  paths.vetrio = VEYRUNE_VETRIO_DIR;
  auto resolver = icons::Resolver::open(paths);
  EXPECT_TRUE(resolver) << resolver.error().describe();
  return std::move(resolver).value();
}

class ShellImages : public testing::Test {
 protected:
  ShellImages() { images.setScale(kScale); }

  // Decodes what was asked for.
  void load() {
    // A request after the others is answered after them.
    bool done = false;
    ImageSlot last;
    images.symbol(last, "action/power", "", static_cast<float>(100 + ++requests_), SK_ColorRED,
                  [&done](const sk_sp<SkImage>&) { done = true; });
    const auto end = std::chrono::steady_clock::now() + 20s;
    while (!done && std::chrono::steady_clock::now() < end) {
      const auto tick = loop.after(5ms, [] {});
      g_main_context_iteration(loop.context(), TRUE);
    }
    EXPECT_TRUE(done);
  }

  foundation::MainLoop loop;
  icons::Loader loader{loop, openResolver()};
  Images images{loader};

 private:
  int requests_ = 0;
};

TEST_F(ShellImages, SetOnlyTheImageAskedForLast) {
  std::vector<std::string> set;
  const auto record = [&set](const char* name) {
    return [&set, name](const sk_sp<SkImage>& image) {
      EXPECT_TRUE(image);
      set.emplace_back(name);
    };
  };
  ImageSlot slot;
  images.symbol(slot, "status/wifi", "low", 24, SK_ColorRED, record("low"));
  images.symbol(slot, "status/wifi", "full", 24, SK_ColorRED, record("full"));
  {
    ImageSlot gone;
    images.symbol(gone, "status/wifi", "medium", 24, SK_ColorRED, record("medium"));
  }
  load();
  EXPECT_EQ(set, std::vector<std::string>{"full"});
  // Cached, but the slot has it already.
  images.symbol(slot, "status/wifi", "full", 24, SK_ColorRED, record("again"));
  EXPECT_EQ(set.size(), 1U);
  ImageSlot other;
  images.symbol(other, "status/wifi", "full", 24, SK_ColorRED, record("cached"));
  EXPECT_EQ(set, (std::vector<std::string>{"full", "cached"}));
}

// The screens as the shell shows them, one scene for each surface.
class ShellScreens : public ShellImages {
 protected:
  struct Part {
    ui::Scene* scene;
    float top;
  };

  ShellScreens() {
    statusScene = std::make_unique<ui::Scene>(loop, appearance, makeStatus());
    statusScene->resize({kWidth, kTop});
    gestureScene =
        std::make_unique<ui::Scene>(loop, appearance, std::make_unique<GestureBar>());
    gestureScene->resize({kWidth, kBottom});
  }

  std::unique_ptr<StatusBar> makeStatus() {
    auto bar = std::make_unique<StatusBar>();
    status = bar.get();
    status->setTime("09:41");
    services::NetworkState network;
    network.wifiPresent = true;
    network.wifiEnabled = true;
    network.connectivity = services::Connectivity::Connected;
    network.networks = {{.ssid = "Home", .name = "Home", .strength = 90, .active = true}};
    const std::array<std::optional<Indicator>, 3> indicators = {
        wifiIndicator(network),
        bluetoothIndicator(services::BluetoothState{.adapter = true, .powered = true}),
        batteryIndicator(services::PowerState{
            .battery = services::BatteryState{.percent = 82,
                                              .charge = services::ChargeState::Discharging}})};
    for (std::size_t i = 0; i < indicators.size(); ++i) {
      const auto slot = static_cast<StatusBar::Slot>(i);
      status->setIndicator(slot, indicators[i]);
      images.symbol(statusSlots_[i], indicators[i]->symbol, indicators[i]->state,
                    StatusBar::kIconSize, appearance.color(ui::ColorRole::TextPrimary),
                    [this, slot](sk_sp<SkImage> image) { status->setImage(slot, image); });
    }
    return bar;
  }

  template <typename T>
  T& show(std::unique_ptr<T> root, SkISize size = kScreen) {
    T& view = *root;
    scene = std::make_unique<ui::Scene>(loop, appearance, std::move(root));
    scene->resize(size);
    return view;
  }

  void settle(int count = 90) {
    for (int i = 0; i < count; ++i) {
      time_ += 16667us;
      scene->frame(time_);
      statusScene->frame(time_);
    }
  }

  // Every control is at least this large, and named (Requirement 20.2).
  void checkTouchTargets() {
    const float minimum = appearance.metrics.minTouch;
    int controls = 0;
    for (const ui::SemanticNode& node : scene->semantics()) {
      if (!ui::isInteractive(node.semantics.role)) {
        continue;
      }
      SCOPED_TRACE(node.semantics.label);
      ++controls;
      EXPECT_FALSE(node.semantics.label.empty());
      EXPECT_GE(node.bounds.width(), minimum);
      EXPECT_GE(node.bounds.height(), minimum);
    }
    EXPECT_GT(controls, 0);
  }

  // The bars with the content between them, and a banner over it.
  void render(const std::string& name, ui::Scene* banner = nullptr, int bannerHeight = 0) {
    const char* wanted = g_getenv("VEYRUNE_GALLERY_DIR");
    const std::string directory = wanted ? wanted : testing::TempDir();
    ASSERT_EQ(g_mkdir_with_parents(directory.c_str(), 0755), 0);
    auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(
        static_cast<int>(kWidth * kScale), static_cast<int>(kHeight * kScale)));
    SkCanvas& canvas = *surface->getCanvas();
    canvas.clear(appearance.color(ui::ColorRole::Background));
    canvas.scale(kScale, kScale);
    std::vector<Part> parts = {{statusScene.get(), 0},
                               {scene.get(), kTop},
                               {gestureScene.get(), kHeight - kBottom}};
    if (banner) {
      EXPECT_GT(bannerHeight, 0);
      parts.push_back({banner, kTop});
    }
    for (const Part& part : parts) {
      canvas.save();
      canvas.translate(0, part.top);
      part.scene->paint(canvas);
      canvas.restore();
    }
    EXPECT_TRUE(testing_support::writePng(directory + "/shell-" + name + ".png", *surface));
  }

  void symbol(const std::string& id, const std::string& state, ui::ColorRole color,
              std::function<void(sk_sp<SkImage>)> set) {
    shadeSlots_.push_back(std::make_unique<ImageSlot>());
    images.symbol(*shadeSlots_.back(), id, state, appearance.metrics.iconSmall,
                  appearance.color(color), std::move(set));
  }

  void application(const std::string& name, float size,
                   std::function<void(sk_sp<SkImage>)> set) {
    shadeSlots_.push_back(std::make_unique<ImageSlot>());
    images.application(*shadeSlots_.back(), name, size, true, std::move(set));
  }

  const ui::Appearance appearance = ui::Appearance::darkGraphite();
  StatusBar* status = nullptr;
  std::unique_ptr<ui::Scene> statusScene;
  std::unique_ptr<ui::Scene> gestureScene;
  std::unique_ptr<ui::Scene> scene;

 private:
  std::array<ImageSlot, 3> statusSlots_;
  std::vector<std::unique_ptr<ImageSlot>> shadeSlots_;
  ui::Time time_{std::chrono::seconds(1)};
};

// Names with icons of Vetrio's compatibility mapping.
const std::vector<std::pair<std::string, std::string>>& installed() {
  static const std::vector<std::pair<std::string, std::string>> names = {
      {"Calculator", "accessories-calculator"}, {"Chromium", "chromium"},
      {"Terminal", "utilities-terminal"},       {"Files", "system-file-manager"},
      {"Editor", "accessories-text-editor"},    {"Music", "multimedia-audio-player"},
      {"Settings", "preferences-system"},       {"Unknown", "org.example.Unknown"}};
  return names;
}

TEST_F(ShellScreens, Home) {
  auto& home = show(std::make_unique<HomeScreen>());
  std::vector<services::ApplicationEntry> entries;
  for (const auto& [name, icon] : installed()) {
    entries.push_back({.id = icon + ".desktop", .name = name, .iconName = icon,
                       .startupClass = ""});
    application(icon, appearance.metrics.iconApplication,
                [&home, id = icon + ".desktop"](sk_sp<SkImage> image) {
                  home.setIcon(id, image);
                });
  }
  home.setApplications(entries);
  load();
  settle();
  checkTouchTargets();
  render("home");
}

TEST_F(ShellScreens, Switcher) {
  auto& switcher = show(std::make_unique<Switcher>());
  switcher.setTasks({{.id = 1, .title = "Terminal"}, {.id = 2, .title = "Veyrune - Chromium"}});
  application("utilities-terminal", TaskCard::kIconSize,
              [&switcher](sk_sp<SkImage> image) { switcher.setIcon(1, image); });
  application("chromium", TaskCard::kIconSize,
              [&switcher](sk_sp<SkImage> image) { switcher.setIcon(2, image); });
  load();
  settle();
  checkTouchTargets();
  render("switcher");
}

TEST_F(ShellScreens, ControlCenter) {
  auto& center = show(std::make_unique<ControlCenter>());
  using Center = ControlCenter;
  center.setToggle(Center::kWifi, Toggle{.on = true, .subtitle = "Home"});
  center.setToggle(Center::kBluetooth, Toggle{.on = false, .subtitle = "Off"});
  center.setToggle(Center::kKeyboard, Toggle{.on = false, .subtitle = "Hidden"});
  center.setSlider(Center::kBrightness, 0.65F, true);
  center.setSlider(Center::kVolume, 0.35F, true);
  center.setNetworks({{.ssid = "a", .name = "Home", .subtitle = "Connected", .signal = "full",
                       .secured = true, .active = true},
                      {.ssid = "b", .name = "Cafe", .subtitle = "Secured", .signal = "medium",
                       .secured = true},
                      {.ssid = "c", .name = "Station", .subtitle = "Open", .signal = "low"}},
                     "", true);
  symbol("status/wifi", "full", ui::ColorRole::OnAccent,
         [&center](sk_sp<SkImage> image) { center.setToggleIcon(Center::kWifi, image); });
  symbol("status/bluetooth", "off", ui::ColorRole::TextPrimary,
         [&center](sk_sp<SkImage> image) { center.setToggleIcon(Center::kBluetooth, image); });
  symbol("status/brightness", "medium", ui::ColorRole::OnAccent,
         [&center](sk_sp<SkImage> image) { center.setSliderIcon(Center::kBrightness, image); });
  symbol("status/volume", "medium", ui::ColorRole::OnAccent,
         [&center](sk_sp<SkImage> image) { center.setSliderIcon(Center::kVolume, image); });
  Center::NetworkIcons icons;
  symbol("status/wifi", "low", ui::ColorRole::TextPrimary,
         [&icons](sk_sp<SkImage> image) { icons.low = image; });
  symbol("status/wifi", "medium", ui::ColorRole::TextPrimary,
         [&icons](sk_sp<SkImage> image) { icons.medium = image; });
  symbol("status/wifi", "full", ui::ColorRole::TextPrimary,
         [&icons](sk_sp<SkImage> image) { icons.full = image; });
  symbol("action/lock", "", ui::ColorRole::TextSecondary,
         [&icons](sk_sp<SkImage> image) { icons.secured = image; });
  const std::array<const char*, 3> actions = {"action/lock", "action/restart", "action/power"};
  for (std::size_t i = 0; i < actions.size(); ++i) {
    symbol(actions[i], "", ui::ColorRole::TextPrimary,
           [&center, id = static_cast<Center::ActionId>(i)](sk_sp<SkImage> image) {
             center.setActionIcon(id, image);
           });
  }
  load();
  center.setNetworkIcons(icons);
  center.open();
  settle();
  checkTouchTargets();
  render("control-center");
}

TEST_F(ShellScreens, Prompt) {
  auto& prompt = show(std::make_unique<Prompt>(
      PromptContent{.title = "Join \u201cCafe\u201d",
                    .message = "Enter the network\u2019s password.",
                    .field = "Password",
                    .confirm = "Join"}));
  prompt.field().setText("secret");
  prompt.field().focus();
  settle();
  checkTouchTargets();
  render("prompt");
}

TEST_F(ShellScreens, Banner) {
  auto& home = show(std::make_unique<HomeScreen>());
  home.setApplications({});
  auto banner = std::make_unique<Banner>();
  Banner& view = *banner;
  services::Notification notification;
  notification.id = 1;
  notification.summary = "Download finished";
  notification.body = "The file is in your Downloads folder.";
  notification.actions = {{.key = "show", .label = "Show in folder"}};
  view.setNotification(notification);
  application("system-file-manager", Banner::kIconSize,
              [&view](sk_sp<SkImage> image) { view.setIcon(image); });
  const auto height = static_cast<int>(view.height());
  auto bannerScene = std::make_unique<ui::Scene>(loop, appearance, std::move(banner));
  bannerScene->resize({kWidth, height});
  load();
  settle(2);
  render("banner", bannerScene.get(), height);
}

}  // namespace
}  // namespace veyrune::shell

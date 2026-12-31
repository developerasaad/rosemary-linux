// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Screens.h"

#include <array>

#include "Interface/Components/Button.h"
#include "Interface/Components/Icon.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Slider.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"

namespace veyrune::toolkit {
namespace {

void addSpacer(View& parent) { parent.emplace<View>().setFlex(1); }

Label& addCentered(View& parent, const char* text, TextRole role, ColorRole color) {
  Label& label = parent.emplace<Label>(text, role, color);
  label.setAlignment(TextAlignment::Center);
  return label;
}

void addStatus(View& parent, const Appearance&) {
  Linear& bar = parent.emplace<Linear>(Axis::Horizontal, 8.0F, Insets::symmetric(24, 8));
  bar.emplace<Label>("14:30", TextRole::Label);
  addSpacer(bar);
  bar.emplace<Label>("Wi-Fi  82 %", TextRole::Label, ColorRole::TextSecondary);
}

std::unique_ptr<View> home(const Appearance& appearance) {
  auto root = std::make_unique<Panel>(ColorRole::Background);
  Linear& content = root->emplace<Linear>(Axis::Vertical, 8.0F);
  addStatus(content, appearance);
  Carousel& carousel = content.emplace<Carousel>();
  carousel.setFlex(1);
  const std::array<const char*, 10> names = {"Files",  "Browser", "Terminal", "Photos", "Music",
                                             "Camera", "Notes",   "Clock",    "Maps",   "Mail"};
  const std::array<SkColor, 5> colors = {0xFF3E6B73, 0xFFB44D24, 0xFF4A4E69, 0xFF6B7F3A,
                                         0xFF8A5A83};
  for (int screen = 0; screen < 2; ++screen) {
    Grid& grid = carousel.addScreen(std::make_unique<Grid>(4, 100.0F, 8.0F, Insets::all(16)));
    for (std::size_t i = 0; i < names.size(); ++i) {
      Button& tile = grid.emplace<Button>(names[i], ButtonStyle::Tile);
      tile.setIcon(sampleIcon(colors[i % colors.size()], static_cast<int>(i)));
      tile.setAlign(Align::Center, Align::Start);
    }
  }
  content.emplace<ScreenIndicator>().setScreens(0, 2);
  content.emplace<View>().setPreferredSize({0, 24});
  return root;
}

std::unique_ptr<View> controlCenter(const Appearance& appearance) {
  auto root = std::make_unique<Panel>(ColorRole::Background);
  Linear& content = root->emplace<Linear>(Axis::Vertical, 12.0F, Insets::all(12));
  addStatus(content, appearance);
  Panel& card =
      content.emplace<Panel>(ColorRole::Surface, appearance.metrics.radiusLarge, Insets::all(16));
  card.setFlex(1);
  Linear& controls = card.emplace<Linear>(Axis::Vertical, 12.0F);
  Grid& toggles = controls.emplace<Grid>(2, appearance.metrics.tileHeight, 12.0F);
  const SkColor ink = appearance.color(ColorRole::TextPrimary);
  ToggleTile& wifi = toggles.emplace<ToggleTile>("Wi-Fi");
  wifi.setSubtitle("Home network");
  wifi.setChecked(true);
  wifi.setIcon(sampleIcon(appearance.color(ColorRole::OnAccent), 1));
  ToggleTile& bluetooth = toggles.emplace<ToggleTile>("Bluetooth");
  bluetooth.setSubtitle("Off");
  bluetooth.setIcon(sampleIcon(ink, 2));
  Slider& brightness = controls.emplace<Slider>("Brightness");
  brightness.setValue(0.65F);
  brightness.setIcon(sampleIcon(appearance.color(ColorRole::OnAccent), 0));
  Slider& volume = controls.emplace<Slider>("Volume");
  volume.setValue(0.35F);
  volume.setIcon(sampleIcon(appearance.color(ColorRole::OnAccent), 2));
  controls.emplace<Label>("Networks", TextRole::Label, ColorRole::TextSecondary);
  List& list = controls.emplace<List>();
  list.setFlex(1);
  const std::array<const char*, 6> networks = {"Home network", "Neighbour", "Cafe",
                                               "Office",       "Printer",   "Station"};
  for (std::size_t i = 0; i < networks.size(); ++i) {
    ListRow& row = list.addRow(std::make_unique<ListRow>(networks[i]));
    row.setIcon(sampleIcon(ink, 1));
    row.setSubtitle(i == 0 ? "Connected" : "Secured");
    row.setSelected(i == 0);
  }
  Linear& actions = controls.emplace<Linear>(Axis::Horizontal, 8.0F);
  actions.emplace<Button>("Lock", ButtonStyle::Tonal).setFlex(1);
  actions.emplace<Button>("Restart", ButtonStyle::Tonal).setFlex(1);
  actions.emplace<Button>("Power off").setFlex(1);
  return root;
}

Screen lockScreen(const Appearance&) {
  auto root = std::make_unique<Panel>(ColorRole::Background);
  Linear& content = root->emplace<Linear>(Axis::Vertical, 8.0F);
  content.emplace<View>().setPreferredSize({0, 96});
  addCentered(content, "14:30", TextRole::Display, ColorRole::TextPrimary);
  addCentered(content, "Tuesday, 29 December", TextRole::Body, ColorRole::TextSecondary);
  addSpacer(content);
  Linear& entry = content.emplace<Linear>(Axis::Vertical, 8.0F, Insets::symmetric(32, 16));
  TextField& password = entry.emplace<TextField>("Password", TextFieldKind::Password);
  password.setSystemKeyboard(false);
  password.setText("secret");
  content.emplace<Keyboard>(
      [field = &password](const KeyEvent& event) { field->handleKey(event); });
  content.emplace<View>().setPreferredSize({0, 16});
  return {"lock", std::move(root), &password};
}

Screen prompt(const Appearance& appearance) {
  auto root = std::make_unique<Panel>(ColorRole::Background);
  root->emplace<Panel>(ColorRole::Scrim);
  Linear& content = root->emplace<Linear>(Axis::Vertical, 16.0F, Insets::all(16));

  Swipeable& banner = content.emplace<Swipeable>(Axis::Vertical, -1);
  Panel& note = banner.setContent(std::make_unique<Panel>(
      ColorRole::Surface, appearance.metrics.radiusMedium, Insets::all(16)));
  Linear& line = note.emplace<Linear>(Axis::Horizontal, 12.0F);
  Icon& icon = line.emplace<Icon>(appearance.metrics.iconMedium);
  icon.setImage(sampleIcon(appearance.color(ColorRole::Accent), 0));
  icon.setAlign(Align::Center, Align::Center);
  Linear& words = line.emplace<Linear>(Axis::Vertical, 2.0F);
  words.setFlex(1);
  words.emplace<Label>("Download finished", TextRole::Headline);
  words.emplace<Label>("The file is in your Downloads folder.", TextRole::Label,
                       ColorRole::TextSecondary);

  addSpacer(content);
  Panel& dialog =
      content.emplace<Panel>(ColorRole::Surface, appearance.metrics.radiusLarge, Insets::all(24));
  Linear& form = dialog.emplace<Linear>(Axis::Vertical, 16.0F);
  form.emplace<Label>("Join \u201cCafe\u201d", TextRole::Title);
  Label& message = form.emplace<Label>("This network is protected. Enter its password to connect.",
                                       TextRole::Body, ColorRole::TextSecondary);
  message.setMaxLines(3);
  TextField& password = form.emplace<TextField>("Password", TextFieldKind::Password);
  Linear& buttons = form.emplace<Linear>(Axis::Horizontal, 8.0F);
  buttons.emplace<Button>("Cancel", ButtonStyle::Plain).setFlex(1);
  buttons.emplace<Button>("Connect").setFlex(1);
  addSpacer(content);
  return {"prompt", std::move(root), &password};
}

}  // namespace

sk_sp<SkImage> sampleIcon(SkColor color, int shape) {
  constexpr int kSide = 165;  // 60 logical pixels at 2.75
  auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(kSide, kSide));
  SkCanvas& canvas = *surface->getCanvas();
  canvas.clear(SK_ColorTRANSPARENT);
  fillRect(canvas, SkRect::MakeWH(kSide, kSide), kSide * 0.28F, color);
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(SkColorGetR(color) + SkColorGetG(color) > 360 ? SkColorSetRGB(0x30, 0x2A, 0x26)
                                                               : SkColorSetRGB(0xF6, 0xF1, 0xE8));
  constexpr float kMiddle = kSide / 2.0F;
  if (shape % 3 == 0) {
    canvas.drawCircle(kMiddle, kMiddle, kSide * 0.22F, paint);
  } else if (shape % 3 == 1) {
    fillRect(canvas, SkRect::MakeXYWH(kSide * 0.28F, kSide * 0.34F, kSide * 0.44F, kSide * 0.32F),
             12, paint.getColor());
  } else {
    fillRect(canvas, SkRect::MakeXYWH(kSide * 0.4F, kSide * 0.25F, kSide * 0.2F, kSide * 0.5F),
             kSide * 0.1F, paint.getColor());
  }
  return surface->makeImageSnapshot();
}

std::vector<Screen> sampleScreens(const Appearance& appearance) {
  std::vector<Screen> screens;
  screens.push_back({"home", home(appearance)});
  screens.push_back({"control-center", controlCenter(appearance)});
  screens.push_back(lockScreen(appearance));
  screens.push_back(prompt(appearance));
  return screens;
}

}  // namespace veyrune::toolkit

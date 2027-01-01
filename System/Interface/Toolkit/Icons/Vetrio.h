// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The packaged part of Vetrio, as its index describes it (Build/Packages/vetrio.py):
// which icons there are, what names map to them and which file suits a use.
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Result.h"

namespace veyrune::icons {

// A Vetrio identifier such as status/wifi, and for an icon with states one of
// them; "" is the default state.
struct VetrioIcon {
  std::string id;
  std::string state;
};

struct VetrioFile {
  std::filesystem::path path;
  bool dark = false;     // the dark appearance
  bool compact = false;  // the compact optical size
  int width = 0;         // of a raster image; 0 for a vector one
};

// Up to this many logical pixels an icon has the compact optical size, where
// Vetrio draws one.
inline constexpr float kCompactSize = 32;

// Whether a file of one width suits pixels device pixels better than a file of
// another: a vector image (width 0), which is drawn at the size it is shown at,
// then a raster image that is not too small, the smaller the better, then the
// largest raster image.
bool betterWidth(int width, int than, int pixels);

// Unchanged after open(), so any thread may read it.
class Vetrio {
 public:
  // The names whose icons stand in for an application, and for a file, that
  // nothing else resolves.
  static constexpr const char* kGenericName = "application-x-executable";
  static constexpr const char* kGenericFileName = "application-x-generic";

  static foundation::Result<Vetrio> open(const std::filesystem::path& directory);

  // The icon that Vetrio maps a freedesktop name to, if it is packaged.
  std::optional<VetrioIcon> lookup(const std::string& name) const;

  // Every name that lookup() knows.
  std::vector<std::string> names() const;

  // The file for an icon shown at size logical pixels, which are pixels device
  // pixels: of the requested appearance where there is one, then of the optical
  // size for that size, then of the best width (betterWidth). Empty if the icon or
  // its state is not packaged.
  std::optional<VetrioFile> file(const VetrioIcon& icon, bool dark, float size, int pixels) const;

 private:
  std::map<std::pair<std::string, std::string>, std::vector<VetrioFile>> files_;  // id, state
  std::map<std::string, std::string> defaultStates_;                              // by id
  std::map<std::string, VetrioIcon> names_;
};

}  // namespace veyrune::icons

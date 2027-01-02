// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Resolver.h"

#include <glib.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>
#include <system_error>
#include <utility>

#include "Interface/Toolkit/Icons/Raster.h"

namespace veyrune::icons {
namespace {

// Longer names are not theme names.
constexpr std::size_t kNameBytes = 255;

// A desktop entry may name its icon with the extension of a file.
std::string withoutExtension(std::string name) {
  for (const std::string_view extension : {".png", ".svg", ".xpm"}) {
    if (name.ends_with(extension)) {
      name.resize(name.size() - extension.size());
      break;
    }
  }
  return name;
}

bool isFile(const std::filesystem::path& file) {
  std::error_code error;
  return std::filesystem::is_regular_file(file, error);
}

// A file that decodeIcon() accepts, going by its name and size.
bool usable(const std::filesystem::path& file) {
  if ((file.extension() != ".png" && file.extension() != ".svg") || !isFile(file)) {
    return false;
  }
  std::error_code error;
  const std::uintmax_t size = std::filesystem::file_size(file, error);
  return !error && size > 0 && size <= kFileBytes;
}

// The width of the images in a directory of an icon theme, such as 48x48,
// 48x48@2 or scalable, which is 0; empty for another directory.
std::optional<int> directoryWidth(std::string_view name) {
  if (name == "scalable") {
    return 0;
  }
  const char* const end = name.data() + name.size();
  int width = 0;
  const auto first = std::from_chars(name.data(), end, width);
  if (first.ec != std::errc{} || width < 1 || width > kSourceSide || first.ptr == end ||
      *first.ptr != 'x') {
    return std::nullopt;
  }
  int height = 0;
  const auto second = std::from_chars(first.ptr + 1, end, height);
  if (second.ec != std::errc{} || height != width) {
    return std::nullopt;
  }
  int scale = 1;
  if (second.ptr != end) {
    if (*second.ptr != '@') {
      return std::nullopt;
    }
    const auto third = std::from_chars(second.ptr + 1, end, scale);
    if (third.ec != std::errc{} || third.ptr != end || scale < 1 || scale > 8) {
      return std::nullopt;
    }
  }
  return width * scale;
}

}  // namespace

IconPaths IconPaths::system() {
  IconPaths paths;
  paths.home = g_get_home_dir();
  paths.data.emplace_back(g_get_user_data_dir());
  for (const char* const* directory = g_get_system_data_dirs(); *directory != nullptr;
       ++directory) {
    paths.data.emplace_back(*directory);
  }
  return paths;
}

int pixelsFor(float size, float scale) {
  const float pixels = std::ceil(size * scale);
  if (!(pixels >= 1)) {  // also not a number
    return 1;
  }
  return pixels >= static_cast<float>(kMaxPixels) ? kMaxPixels : static_cast<int>(pixels);
}

foundation::Result<Resolver> Resolver::open(IconPaths paths) {
  foundation::Result<Vetrio> vetrio = Vetrio::open(paths.vetrio);
  if (!vetrio) {
    return vetrio.error();
  }
  Resolver resolver(std::move(paths), std::move(vetrio).value());
  for (const bool dark : {false, true}) {
    for (const char* const name : {Vetrio::kGenericName, Vetrio::kGenericFileName}) {
      std::vector<Candidate> generic;
      resolver.appendGeneric(generic, name, dark, ApplicationIcon{}.size, kMaxPixels);
      if (generic.empty()) {
        return foundation::Error{"icons", "the Vetrio package has no generic icon"};
      }
    }
  }
  return resolver;
}

std::optional<std::filesystem::path> Resolver::ownIcon(const std::string& name, int pixels) const {
  if (name.empty() || name.find('\0') != std::string::npos) {
    return std::nullopt;
  }
  if (const std::filesystem::path given(name); given.is_absolute()) {
    return usable(given) ? std::optional(given) : std::nullopt;
  }
  // A theme name is one file name, so nothing leaves the theme's directories.
  if (name.size() > kNameBytes || name.find('/') != std::string::npos || name.front() == '.') {
    return std::nullopt;
  }
  const std::string stem = withoutExtension(name);

  std::vector<std::filesystem::path> bases;
  if (!paths_.home.empty()) {
    bases.push_back(paths_.home / ".icons");
  }
  for (const std::filesystem::path& data : paths_.data) {
    bases.push_back(data / "icons");
  }
  std::optional<std::filesystem::path> best;
  int bestWidth = 0;
  for (const std::filesystem::path& base : bases) {
    std::error_code error;
    for (std::filesystem::directory_iterator entry(base / "hicolor", error), end;
         !error && entry != end; entry.increment(error)) {
      const std::optional<int> width = directoryWidth(entry->path().filename().string());
      if (!width) {
        continue;
      }
      for (const char* const extension : {".png", ".svg"}) {
        std::filesystem::path file = entry->path() / "apps" / (stem + extension);
        const int fileWidth = std::string_view(extension) == ".svg" ? 0 : *width;
        if (usable(file) && (!best || betterWidth(fileWidth, bestWidth, pixels))) {
          best = std::move(file);
          bestWidth = fileWidth;
        }
      }
    }
  }
  if (best) {
    return best;
  }
  for (const std::filesystem::path& data : paths_.data) {
    for (const char* const extension : {".png", ".svg"}) {
      std::filesystem::path file = data / "pixmaps" / (stem + extension);
      if (usable(file)) {
        return file;
      }
    }
  }
  return std::nullopt;
}

void Resolver::append(std::vector<Candidate>& candidates, const VetrioIcon& icon, Origin origin,
                      bool dark, float size, int pixels) const {
  if (const std::optional<VetrioFile> file = vetrio_.file(icon, dark, size, pixels);
      file && isFile(file->path)) {
    candidates.push_back({file->path, origin, file->dark});
  }
}

void Resolver::appendGeneric(std::vector<Candidate>& candidates, const char* name, bool dark,
                             float size, int pixels) const {
  if (const std::optional<VetrioIcon> generic = vetrio_.lookup(name)) {
    append(candidates, *generic, Origin::Generic, dark, size, pixels);
  }
}

std::vector<Candidate> Resolver::resolve(const ApplicationIcon& icon) const {
  const int pixels = pixelsFor(icon.size, icon.scale);
  std::vector<Candidate> candidates;
  if (const std::optional<VetrioIcon> mapped = vetrio_.lookup(withoutExtension(icon.name))) {
    append(candidates, *mapped, Origin::Vetrio, icon.dark, icon.size, pixels);
  }
  if (std::optional<std::filesystem::path> own = ownIcon(icon.name, pixels)) {
    candidates.push_back({std::move(*own), Origin::Application, false});
  }
  appendGeneric(candidates, Vetrio::kGenericName, icon.dark, icon.size, pixels);
  return candidates;
}

std::vector<Candidate> Resolver::resolve(const FileIcon& icon) const {
  const int pixels = pixelsFor(icon.size, icon.scale);
  std::vector<Candidate> candidates;
  // Every name that Vetrio draws, so that the next stands in for a file that is
  // missing or cannot be decoded.
  for (const std::string& name : icon.names) {
    if (const std::optional<VetrioIcon> mapped = vetrio_.lookup(name)) {
      append(candidates, *mapped, Origin::Vetrio, icon.dark, icon.size, pixels);
    }
  }
  appendGeneric(candidates, Vetrio::kGenericFileName, icon.dark, icon.size, pixels);
  return candidates;
}

std::vector<Candidate> Resolver::resolve(const PackagedIcon& icon) const {
  const int pixels = pixelsFor(icon.size, icon.scale);
  std::vector<Candidate> candidates;
  append(candidates, {icon.id, ""}, Origin::Vetrio, icon.dark, icon.size, pixels);
  appendGeneric(candidates, Vetrio::kGenericName, icon.dark, icon.size, pixels);
  return candidates;
}

std::vector<Candidate> Resolver::resolve(const SymbolIcon& icon) const {
  const int pixels = pixelsFor(icon.size, icon.scale);
  std::vector<Candidate> candidates;
  // The default appearance, whose colour is currentColor.
  append(candidates, {icon.id, icon.state}, Origin::Vetrio, false, icon.size, pixels);
  if (candidates.empty() && !icon.state.empty()) {
    append(candidates, {icon.id, ""}, Origin::Vetrio, false, icon.size, pixels);
  }
  appendGeneric(candidates, Vetrio::kGenericName, false, icon.size, pixels);
  return candidates;
}

}  // namespace veyrune::icons

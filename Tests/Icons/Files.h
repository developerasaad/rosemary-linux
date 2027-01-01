// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A temporary XDG data directory that the icon tests fill.
#pragma once

#include <gtest/gtest.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

#include "Interface/Toolkit/Icons/Resolver.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"

namespace veyrune::icons {

inline const std::filesystem::path kVetrio = VEYRUNE_VETRIO_DIR;

// A vector image that follows the colour of its surroundings, black by default.
inline constexpr std::string_view kSquare =
    R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16">)"
    R"(<rect width="16" height="16" fill="currentColor"/></svg>)";

// A PNG image of 256 by 256 pixels, all of one opaque red: Vetrio is vector
// images only.
inline constexpr std::array<unsigned char, 103> kPng = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
    0x52, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x66,
    0xbc, 0x3a, 0x25, 0x00, 0x00, 0x00, 0x03, 0x50, 0x4c, 0x54, 0x45, 0xff, 0x00, 0x00, 0x19,
    0xe2, 0x09, 0x37, 0x00, 0x00, 0x00, 0x1f, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0xed, 0xc1,
    0x01, 0x0d, 0x00, 0x00, 0x00, 0xc2, 0xa0, 0xf7, 0x4f, 0x6d, 0x0e, 0x37, 0xa0, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbe, 0x0d, 0x21, 0x00, 0x00, 0x01, 0x60, 0xe4, 0x9d,
    0x97, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

class TemporaryDirectory {
 public:
  TemporaryDirectory() {
    std::string name = (std::filesystem::temp_directory_path() / "veyrune-icons-XXXXXX").string();
    if (mkdtemp(name.data()) == nullptr) {
      ADD_FAILURE() << "cannot make a temporary directory";
    }
    path_ = name;
  }
  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& path() const { return path_; }

  std::filesystem::path write(const std::string& name, std::string_view content) const {
    const std::filesystem::path file = make(name);
    std::ofstream(file, std::ios::binary) << content;
    return file;
  }

  std::filesystem::path writePng(const std::string& name) const {
    return write(name, {reinterpret_cast<const char*>(kPng.data()), kPng.size()});
  }

 private:
  std::filesystem::path make(const std::string& name) const {
    const std::filesystem::path file = path_ / name;
    std::filesystem::create_directories(file.parent_path());
    return file;
  }

  std::filesystem::path path_;
};

// The Vetrio package, with data as the only XDG data directory.
inline IconPaths testPaths(const std::filesystem::path& data) {
  IconPaths paths;
  paths.vetrio = kVetrio;
  paths.data = {data};
  return paths;
}

inline SkColor colorAt(const sk_sp<SkImage>& image, int x, int y) {
  SkPixmap pixels;
  if (!image || !image->peekPixels(&pixels)) {
    ADD_FAILURE() << "the image has no pixels to read";
    return SK_ColorTRANSPARENT;
  }
  return pixels.getColor(x, y);
}

// Whether the image shows nothing at all.
inline bool isBlank(const sk_sp<SkImage>& image) {
  for (int y = 0; image && y < image->height(); ++y) {
    for (int x = 0; x < image->width(); ++x) {
      if (SkColorGetA(colorAt(image, x, y)) != 0) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace veyrune::icons

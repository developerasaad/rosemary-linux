// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Which file shows an icon. Vetrio is the source of the system's icons: an
// application whose icon name Vetrio maps is shown with Vetrio's, another with
// its own, and one with neither with Vetrio's generic executable. Files and
// folders, and the symbols of the interface, are always Vetrio's. It reads the
// file system, so it is for a worker thread; see Loader.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Result.h"
#include "Interface/Toolkit/Icons/Vetrio.h"
#include "include/core/SkColor.h"

namespace veyrune::icons {

struct IconPaths {
  std::filesystem::path vetrio = "/usr/share/veyrune-vetrio";
  std::filesystem::path home;               // for ~/.icons; empty to leave it out
  std::vector<std::filesystem::path> data;  // XDG data directories, the first one wins

  // The directories of the current user and system.
  static IconPaths system();
};

struct ApplicationIcon {
  std::string name = {};  // the Icon key of a desktop entry: a theme name or an absolute path
  float size = 60;        // logical pixels
  float scale = 1;        // of the output
  bool dark = false;
};

// The icon of a file or folder: the first of the theme names, such as
// image-png and image-x-generic, that Vetrio has a usable file for, else its
// generic document.
struct FileIcon {
  std::vector<std::string> names = {};
  float size = 40;  // logical pixels
  float scale = 1;
  bool dark = false;
};

// An icon of Vetrio by its identifier, such as settings/wifi, shown in its own
// colours.
struct PackagedIcon {
  std::string id = {};
  float size = 32;  // logical pixels
  float scale = 1;
  bool dark = false;
};

// A symbol of Vetrio, drawn in one colour: any of its action/ and status/
// identifiers. Warning parts keep Vetrio's colours.
struct SymbolIcon {
  std::string id = {};     // such as status/wifi
  std::string state = {};  // such as medium; "" for the default
  float size = 24;
  float scale = 1;
  SkColor color = SK_ColorBLACK;  // such as Appearance::color(); alpha is ignored
};

enum class Origin {
  Application,  // the application's own file, never recoloured or masked
  Vetrio,       // what was asked for, from Vetrio
  Generic,      // Vetrio's generic icon instead
};

struct Candidate {
  std::filesystem::path path = {};
  Origin origin = Origin::Generic;
  bool dark = false;  // Vetrio's dark appearance
};

// The device pixels of a length, from 1 to kMaxPixels.
int pixelsFor(float size, float scale);

// Unchanged after open(), so any thread may use it.
class Resolver {
 public:
  // Fails if the Vetrio package or its generic icon is missing.
  static foundation::Result<Resolver> open(IconPaths paths);

  // Existing files, the one to show first; the others stand in for a file that
  // cannot be decoded.
  std::vector<Candidate> resolve(const ApplicationIcon& icon) const;
  std::vector<Candidate> resolve(const FileIcon& icon) const;
  std::vector<Candidate> resolve(const PackagedIcon& icon) const;
  std::vector<Candidate> resolve(const SymbolIcon& icon) const;

  const Vetrio& vetrio() const { return vetrio_; }

 private:
  Resolver(IconPaths paths, Vetrio vetrio) : paths_(std::move(paths)), vetrio_(std::move(vetrio)) {}

  // In the hicolor theme or among the pixmaps, or at an absolute path.
  std::optional<std::filesystem::path> ownIcon(const std::string& name, int pixels) const;
  // Appends the Vetrio file of the icon, if there is one.
  void append(std::vector<Candidate>& candidates, const VetrioIcon& icon, Origin origin, bool dark,
              float size, int pixels) const;
  // The generic icon that name maps to.
  void appendGeneric(std::vector<Candidate>& candidates, const char* name, bool dark, float size,
                     int pixels) const;

  IconPaths paths_;
  Vetrio vetrio_;
};

}  // namespace veyrune::icons

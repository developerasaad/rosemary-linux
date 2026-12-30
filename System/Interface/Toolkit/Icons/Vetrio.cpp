// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Vetrio.h"

#include <charconv>
#include <fstream>
#include <string_view>
#include <system_error>

namespace veyrune::icons {
namespace {

std::vector<std::string_view> split(std::string_view line) {
  std::vector<std::string_view> fields;
  while (true) {
    const std::size_t tab = line.find('\t');
    fields.push_back(line.substr(0, tab));
    if (tab == std::string_view::npos) {
      return fields;
    }
    line.remove_prefix(tab + 1);
  }
}

std::string orEmpty(std::string_view field) { return field == "-" ? "" : std::string(field); }

}  // namespace

bool betterWidth(int width, int than, int pixels) {
  const auto rank = [pixels](int candidate) {
    if (candidate >= pixels) {
      return 2;
    }
    return candidate == 0 ? 1 : 0;
  };
  if (rank(width) != rank(than)) {
    return rank(width) > rank(than);
  }
  return rank(width) == 2 ? width < than : width > than;
}

foundation::Result<Vetrio> Vetrio::open(const std::filesystem::path& directory) {
  const std::filesystem::path index = directory / "index.tsv";
  std::ifstream stream(index);
  if (!stream) {
    return foundation::Error{"icons", "cannot read " + index.string()};
  }
  Vetrio vetrio;
  std::string line;
  for (int number = 1; std::getline(stream, line); ++number) {
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const std::vector<std::string_view> fields = split(line);
    if (fields[0] == "icon" && fields.size() == 7) {
      VetrioFile file;
      file.dark = fields[3] == "dark";
      file.compact = fields[4] == "compact";
      const std::string_view width = fields[5];
      const auto parsed = std::from_chars(width.data(), width.data() + width.size(), file.width);
      const std::filesystem::path relative(fields[6]);
      bool safe = parsed.ec == std::errc{} && !relative.empty() && relative.is_relative();
      for (const std::filesystem::path& part : relative) {
        safe = safe && part != "..";
      }
      if (safe) {
        file.path = directory / relative;
        vetrio.files_[{std::string(fields[1]), orEmpty(fields[2])}].push_back(std::move(file));
        continue;
      }
    } else if (fields[0] == "default" && fields.size() == 3) {
      vetrio.defaultStates_.emplace(fields[1], fields[2]);
      continue;
    } else if (fields[0] == "name" && fields.size() == 4) {
      vetrio.names_.emplace(std::string(fields[1]),
                            VetrioIcon{std::string(fields[2]), orEmpty(fields[3])});
      continue;
    }
    return foundation::Error{"icons",
                             index.string() + ": line " + std::to_string(number) + " is malformed"};
  }
  return vetrio;
}

std::optional<VetrioIcon> Vetrio::lookup(const std::string& name) const {
  const auto found = names_.find(name);
  if (found == names_.end()) {
    return std::nullopt;
  }
  return found->second;
}

std::vector<std::string> Vetrio::names() const {
  std::vector<std::string> names;
  names.reserve(names_.size());
  for (const auto& [name, icon] : names_) {
    names.push_back(name);
  }
  return names;
}

std::optional<VetrioFile> Vetrio::file(const VetrioIcon& icon, bool dark, float size,
                                       int pixels) const {
  std::string state = icon.state;
  if (state.empty()) {
    if (const auto found = defaultStates_.find(icon.id); found != defaultStates_.end()) {
      state = found->second;
    }
  }
  const auto variants = files_.find({icon.id, state});
  if (variants == files_.end()) {
    return std::nullopt;
  }
  // The requested appearance and optical size, else the regular ones.
  for (const bool wantDark : {dark, false}) {
    for (const bool wantCompact : {size <= kCompactSize, false}) {
      const VetrioFile* best = nullptr;
      for (const VetrioFile& candidate : variants->second) {
        if (candidate.dark == wantDark && candidate.compact == wantCompact &&
            (best == nullptr || betterWidth(candidate.width, best->width, pixels))) {
          best = &candidate;
        }
      }
      if (best != nullptr) {
        return *best;
      }
    }
  }
  return std::nullopt;
}

}  // namespace veyrune::icons

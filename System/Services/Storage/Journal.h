// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The durable record of one operation: what was asked, what it planned and how
// far it came, a line for each step. Lines are appended and never rewritten, so
// a record survives a crash at any point; an incomplete last line is ignored.
// Fields are escaped so that any name, UTF-8 or not, can be kept.

#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "Foundation/UniqueFd.h"

namespace veyrune::services {

class Journal {
 public:
  using Line = std::vector<std::string>;

  Journal() = default;
  // Appends to the file, creating it (with its folder) if needed.
  explicit Journal(std::string path);

  bool open() const { return static_cast<bool>(file_); }
  const std::string& path() const { return path_; }
  void append(std::initializer_list<std::string_view> fields);
  void append(const Line& fields);
  // Makes what was appended survive a loss of power.
  void sync();
  // Deletes the record.
  void remove();

  // The complete lines of a record; empty if it cannot be read.
  static std::vector<Line> read(const std::string& path);

 private:
  void write(std::string line);

  std::string path_;
  foundation::UniqueFd file_;
};

}  // namespace veyrune::services

// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Journal.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <utility>

#include "Foundation/Handle.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

// A record larger than this is damaged or hostile.
constexpr gsize kLargestRecord = gsize{256} << 20;
constexpr char kDigits[] = "0123456789ABCDEF";

void escape(std::string& into, std::string_view field) {
  for (const char c : field) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte <= 0x20 || byte == '%' || byte >= 0x7F) {
      into += '%';
      into += kDigits[byte >> 4];
      into += kDigits[byte & 0x0F];
    } else {
      into += c;
    }
  }
}

int value(char digit) {
  if (digit >= '0' && digit <= '9') {
    return digit - '0';
  }
  if (digit >= 'A' && digit <= 'F') {
    return digit - 'A' + 10;
  }
  return -1;
}

std::string unescape(std::string_view field) {
  std::string result;
  for (std::size_t i = 0; i < field.size(); ++i) {
    if (field[i] == '%' && i + 2 < field.size() && value(field[i + 1]) >= 0 &&
        value(field[i + 2]) >= 0) {
      result += static_cast<char>(value(field[i + 1]) * 16 + value(field[i + 2]));
      i += 2;
    } else {
      result += field[i];
    }
  }
  return result;
}

}  // namespace

Journal::Journal(std::string path) : path_(std::move(path)) {
  g_mkdir_with_parents(parentOf(path_).c_str(), S_IRWXU);
  file_.reset(::open(path_.c_str(), O_RDWR | O_APPEND | O_CREAT | O_CLOEXEC, S_IRUSR | S_IWUSR));
  if (!file_) {
    g_warning("storage: cannot open %s: %s", path_.c_str(), g_strerror(errno));
    return;
  }
  // A line torn by a loss of power goes, so that the next one stays whole.
  struct stat info{};
  off_t end = fstat(file_.get(), &info) == 0 ? info.st_size : 0;
  char last = '\n';
  while (end > 0 && pread(file_.get(), &last, 1, end - 1) == 1 && last != '\n') {
    --end;
  }
  if (end < info.st_size && ftruncate(file_.get(), end) != 0) {
    g_warning("storage: cannot repair %s: %s", path_.c_str(), g_strerror(errno));
  }
}

void Journal::append(std::initializer_list<std::string_view> fields) {
  std::string line;
  for (const std::string_view field : fields) {
    if (!line.empty()) {
      line += ' ';
    }
    // An empty field is kept apart from a missing one.
    if (field.empty()) {
      line += "%-";
    } else {
      escape(line, field);
    }
  }
  write(std::move(line));
}

void Journal::append(const Line& fields) {
  std::string line;
  for (const std::string& field : fields) {
    if (!line.empty()) {
      line += ' ';
    }
    if (field.empty()) {
      line += "%-";
    } else {
      escape(line, field);
    }
  }
  write(std::move(line));
}

void Journal::write(std::string line) {
  if (!file_) {
    return;
  }
  line += '\n';
  std::size_t sent = 0;
  while (sent < line.size()) {
    const ssize_t count = ::write(file_.get(), line.data() + sent, line.size() - sent);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      g_warning("storage: cannot write %s: %s", path_.c_str(), g_strerror(errno));
      return;
    }
    sent += static_cast<std::size_t>(count);
  }
}

void Journal::sync() {
  if (file_) {
    fdatasync(file_.get());
  }
}

void Journal::remove() {
  file_.reset();
  if (!path_.empty()) {
    unlink(path_.c_str());
  }
}

std::vector<Journal::Line> Journal::read(const std::string& path) {
  struct stat info{};
  if (stat(path.c_str(), &info) != 0 || static_cast<gsize>(info.st_size) > kLargestRecord) {
    return {};
  }
  gchar* raw = nullptr;
  gsize length = 0;
  if (!g_file_get_contents(path.c_str(), &raw, &length, nullptr)) {
    return {};
  }
  const foundation::GCharPtr owned(raw);
  std::string_view text(raw, length);
  std::vector<Line> lines;
  std::size_t end = 0;
  // Only lines that were completely written.
  while ((end = text.find('\n')) != std::string_view::npos) {
    std::string_view line = text.substr(0, end);
    text.remove_prefix(end + 1);
    Line fields;
    while (!line.empty()) {
      const std::size_t space = line.find(' ');
      const std::string_view field = line.substr(0, space);
      fields.push_back(field == "%-" ? std::string() : unescape(field));
      line = space == std::string_view::npos ? std::string_view() : line.substr(space + 1);
    }
    if (!fields.empty()) {
      lines.push_back(std::move(fields));
    }
  }
  return lines;
}

}  // namespace veyrune::services

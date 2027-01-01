// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Toolkit/Drag.h"

#include <glib.h>

#include <string_view>

#include "Foundation/Handle.h"

namespace veyrune::toolkit {
namespace {

bool uris(const std::string& type) { return type == kFileDragType || type == kUriDragType; }

}  // namespace

bool carriesText(const Drag& drag) {
  return uris(drag.type) || drag.type == kTextDragType || drag.type == kPlainDragType ||
         drag.type == "UTF8_STRING";
}

std::vector<std::string> droppedItems(const Drag& drag) {
  std::vector<std::string> items;
  if (drag.data.empty() || !carriesText(drag)) {
    return items;
  }
  if (!uris(drag.type)) {
    if (g_utf8_validate(drag.data.data(), static_cast<gssize>(drag.data.size()), nullptr)) {
      items.push_back(drag.data);
    }
    return items;
  }
  std::string_view rest = drag.data;
  while (!rest.empty()) {
    const std::size_t end = rest.find('\n');
    std::string_view line = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\0')) {
      line.remove_suffix(1);
    }
    // A comment of the format starts with '#'.
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const std::string uri(line);
    const foundation::GCharPtr path(g_filename_from_uri(uri.c_str(), nullptr, nullptr));
    const std::string item = path ? path.get() : uri;
    if (g_utf8_validate(item.data(), static_cast<gssize>(item.size()), nullptr)) {
      items.push_back(item);
    }
  }
  return items;
}

}  // namespace veyrune::toolkit

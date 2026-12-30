// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Foundation/Text.h"

#include <glib.h>

#include <algorithm>

#include "Foundation/Handle.h"

namespace veyrune::services {
namespace {

// Embeddings, overrides and isolates could make one name read as another.
bool isDirectionControl(gunichar c) {
  return c == 0x061C || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
}

}  // namespace

std::string displayText(std::string_view raw, std::size_t maxBytes, Newlines newlines) {
  if (raw.empty()) {
    return {};
  }
  // Nothing past this can contribute to the result, however long the input is.
  raw = raw.substr(0, std::min(raw.size(), maxBytes + 4));
  const foundation::GCharPtr valid(g_utf8_make_valid(raw.data(), static_cast<gssize>(raw.size())));
  std::string text;
  for (const char* at = valid.get(); *at != '\0'; at = g_utf8_next_char(at)) {
    gunichar c = g_utf8_get_char(at);
    if (isDirectionControl(c)) {
      continue;
    }
    const bool newline = c == '\n' && newlines == Newlines::Keep;
    // Line and paragraph separators break lines too.
    if (!newline && (g_unichar_iscntrl(c) || c == 0x2028 || c == 0x2029)) {
      c = ' ';
    }
    char encoded[6];
    const auto length = static_cast<std::size_t>(g_unichar_to_utf8(c, encoded));
    if (text.size() + length > maxBytes) {
      break;
    }
    text.append(encoded, length);
  }
  return text;
}

}  // namespace veyrune::services

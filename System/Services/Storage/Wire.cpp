// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Wire.h"

#include <cstring>

#include "Foundation/Handle.h"
#include "Foundation/Text.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services::wire {
namespace {

constexpr std::size_t kTextBytes = 1024;
// Bounds what a caller can make the service hold.
constexpr std::size_t kMostSources = 100000;

std::string safe(const std::string& text) { return displayText(text, kTextBytes); }

void add(GVariantBuilder* into, const char* key, GVariant* value) {
  g_variant_builder_add(into, "{sv}", key, value);
}

GVariant* strings(const std::vector<std::string>& values) {
  GVariantBuilder builder;
  g_variant_builder_init(&builder, G_VARIANT_TYPE_STRING_ARRAY);
  for (const std::string& value : values) {
    g_variant_builder_add(&builder, "s", value.c_str());
  }
  return g_variant_builder_end(&builder);
}

std::vector<std::string> stringsOf(GVariant* array) {
  std::vector<std::string> values;
  GVariantIter items;
  g_variant_iter_init(&items, array);
  const char* value = nullptr;
  while (g_variant_iter_next(&items, "&s", &value)) {
    values.emplace_back(value);
  }
  return values;
}

std::string stringOf(GVariant* dictionary, const char* key) {
  const char* value = nullptr;
  return g_variant_lookup(dictionary, key, "&s", &value) ? std::string(value) : std::string();
}

std::uint64_t u64Of(GVariant* dictionary, const char* key) {
  guint64 value = 0;
  g_variant_lookup(dictionary, key, "t", &value);
  return value;
}

std::uint32_t u32Of(GVariant* dictionary, const char* key) {
  guint32 value = 0;
  g_variant_lookup(dictionary, key, "u", &value);
  return value;
}

bool boolOf(GVariant* dictionary, const char* key) {
  gboolean value = FALSE;
  g_variant_lookup(dictionary, key, "b", &value);
  return value != FALSE;
}

}  // namespace

GVariant* pack(const OperationInfo& operation) {
  GVariantBuilder builder;
  g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
  add(&builder, "id", g_variant_new_uint64(operation.id));
  add(&builder, "type", g_variant_new_string(std::string(toString(operation.type)).c_str()));
  add(&builder, "state", g_variant_new_string(std::string(toString(operation.state)).c_str()));
  add(&builder, "sources", strings(operation.sources));
  add(&builder, "source-count", g_variant_new_uint32(operation.sourceCount));
  add(&builder, "destination", g_variant_new_string(operation.destination.c_str()));
  add(&builder, "label", g_variant_new_string(safe(operation.label).c_str()));
  add(&builder, "current", g_variant_new_string(safe(operation.current).c_str()));
  add(&builder, "bytes-done", g_variant_new_uint64(operation.bytesDone));
  add(&builder, "bytes-total", g_variant_new_uint64(operation.bytesTotal));
  add(&builder, "items-done", g_variant_new_uint32(operation.itemsDone));
  add(&builder, "items-total", g_variant_new_uint32(operation.itemsTotal));
  add(&builder, "speed", g_variant_new_uint64(operation.speed));
  add(&builder, "seconds-left", g_variant_new_int64(operation.secondsLeft));
  add(&builder, "error", g_variant_new_string(safe(operation.error).c_str()));
  add(&builder, "failed", strings(operation.failed));
  add(&builder, "no-trash", g_variant_new_boolean(operation.noTrash));
  add(&builder, "from-clipboard", g_variant_new_boolean(operation.fromClipboard));
  if (operation.conflict) {
    const Conflict& conflict = *operation.conflict;
    add(&builder, "conflict",
        g_variant_new("(usssbbttxxbbb)", conflict.serial, conflict.source.c_str(),
                      conflict.destination.c_str(), safe(conflict.name).c_str(),
                      static_cast<gboolean>(conflict.sourceIsFolder),
                      static_cast<gboolean>(conflict.destinationIsFolder),
                      static_cast<guint64>(conflict.sourceBytes),
                      static_cast<guint64>(conflict.destinationBytes),
                      static_cast<gint64>(conflict.sourceModified),
                      static_cast<gint64>(conflict.destinationModified),
                      static_cast<gboolean>(conflict.replaceable),
                      static_cast<gboolean>(conflict.others),
                      static_cast<gboolean>(conflict.more)));
  }
  return g_variant_builder_end(&builder);
}

std::optional<OperationInfo> unpack(GVariant* dictionary) {
  const std::optional<OperationType> type = operationType(stringOf(dictionary, "type"));
  const std::optional<OperationState> state = operationState(stringOf(dictionary, "state"));
  if (!type || !state) {
    return std::nullopt;
  }
  OperationInfo operation;
  operation.id = u64Of(dictionary, "id");
  operation.type = *type;
  operation.state = *state;
  if (const foundation::GVariantPtr value{
          g_variant_lookup_value(dictionary, "sources", G_VARIANT_TYPE_STRING_ARRAY)}) {
    operation.sources = stringsOf(value.get());
  }
  if (const foundation::GVariantPtr value{
          g_variant_lookup_value(dictionary, "failed", G_VARIANT_TYPE_STRING_ARRAY)}) {
    operation.failed = stringsOf(value.get());
  }
  operation.sourceCount = u32Of(dictionary, "source-count");
  operation.destination = stringOf(dictionary, "destination");
  operation.label = stringOf(dictionary, "label");
  operation.current = stringOf(dictionary, "current");
  operation.bytesDone = u64Of(dictionary, "bytes-done");
  operation.bytesTotal = u64Of(dictionary, "bytes-total");
  operation.itemsDone = u32Of(dictionary, "items-done");
  operation.itemsTotal = u32Of(dictionary, "items-total");
  operation.speed = u64Of(dictionary, "speed");
  gint64 left = -1;
  g_variant_lookup(dictionary, "seconds-left", "x", &left);
  operation.secondsLeft = left;
  operation.error = stringOf(dictionary, "error");
  operation.noTrash = boolOf(dictionary, "no-trash");
  operation.fromClipboard = boolOf(dictionary, "from-clipboard");
  guint32 serial = 0;
  const char* source = nullptr;
  const char* destination = nullptr;
  const char* name = nullptr;
  gboolean sourceFolder = FALSE;
  gboolean destinationFolder = FALSE;
  guint64 sourceBytes = 0;
  guint64 destinationBytes = 0;
  gint64 sourceModified = 0;
  gint64 destinationModified = 0;
  gboolean replaceable = FALSE;
  gboolean others = FALSE;
  gboolean more = FALSE;
  if (g_variant_lookup(dictionary, "conflict", "(u&s&s&sbbttxxbbb)", &serial, &source, &destination,
                       &name, &sourceFolder, &destinationFolder, &sourceBytes, &destinationBytes,
                       &sourceModified, &destinationModified, &replaceable, &others, &more)) {
    operation.conflict = Conflict{.serial = serial,
                                  .source = source,
                                  .destination = destination,
                                  .name = name,
                                  .sourceIsFolder = sourceFolder != FALSE,
                                  .destinationIsFolder = destinationFolder != FALSE,
                                  .sourceBytes = sourceBytes,
                                  .destinationBytes = destinationBytes,
                                  .sourceModified = sourceModified,
                                  .destinationModified = destinationModified,
                                  .replaceable = replaceable != FALSE,
                                  .others = others != FALSE,
                                  .more = more != FALSE};
  }
  return operation;
}

GVariant* packRequest(const OperationRequest& request) {
  return g_variant_new(
      "(s@ass@ayb)", std::string(toString(request.type)).c_str(), strings(request.sources),
      request.destination.c_str(),
      g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, request.name.data(), request.name.size(), 1),
      static_cast<gboolean>(request.fromClipboard));
}

std::optional<OperationRequest> unpackRequest(GVariant* parameters) {
  const char* type = nullptr;
  GVariant* rawSources = nullptr;
  const char* destination = nullptr;
  GVariant* rawName = nullptr;
  gboolean fromClipboard = FALSE;
  g_variant_get(parameters, "(&s@as&s@ayb)", &type, &rawSources, &destination, &rawName,
                &fromClipboard);
  const foundation::GVariantPtr sources(rawSources);
  const foundation::GVariantPtr name(rawName);
  const std::optional<OperationType> parsed = operationType(type);
  if (!parsed || g_variant_n_children(sources.get()) > kMostSources) {
    return std::nullopt;
  }
  gsize length = 0;
  const auto* bytes = static_cast<const char*>(g_variant_get_fixed_array(name.get(), &length, 1));
  OperationRequest request;
  request.type = *parsed;
  request.sources = stringsOf(sources.get());
  request.destination = destination;
  if (bytes != nullptr) {
    request.name.assign(bytes, length);
  }
  request.fromClipboard = fromClipboard != FALSE;
  return request;
}

}  // namespace veyrune::services::wire

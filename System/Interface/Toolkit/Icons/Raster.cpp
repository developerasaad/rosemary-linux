// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Raster.h"

#include <fcntl.h>
#include <librsvg/rsvg.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

#include "Foundation/Handle.h"
#include "Foundation/UniqueFd.h"
#include "include/codec/SkCodec.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkData.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::icons {
namespace {

using foundation::Error;
using foundation::Result;

Error failure(const std::filesystem::path& file, std::string_view reason) {
  return {"icons", file.string() + ": " + std::string(reason)};
}

// The content of a regular file of at most kFileBytes. A pipe or a device, which
// a desktop entry may name, neither blocks nor is read.
Result<std::string> read(const std::filesystem::path& file) {
  const foundation::UniqueFd fd(::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY));
  struct stat status = {};
  if (!fd || ::fstat(fd.get(), &status) != 0) {
    return failure(file, "cannot be opened");
  }
  if (!S_ISREG(status.st_mode) || status.st_size <= 0 ||
      static_cast<std::uintmax_t>(status.st_size) > kFileBytes) {
    return failure(file, "is not a file of an acceptable size");
  }
  std::string content(static_cast<std::size_t>(status.st_size), '\0');
  std::size_t done = 0;
  while (done < content.size()) {
    const ssize_t count = ::read(fd.get(), content.data() + done, content.size() - done);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      return failure(file, "cannot be read");
    }
    done += static_cast<std::size_t>(count);
  }
  return content;
}

Result<sk_sp<SkImage>> decodePng(const std::filesystem::path& file, const std::string& content,
                                 int pixels) {
  if (!content.starts_with("\x89PNG\r\n\x1a\n")) {
    return failure(file, "is not a PNG image");
  }
  const auto codec = SkCodec::MakeFromData(SkData::MakeWithoutCopy(content.data(), content.size()));
  if (!codec) {
    return failure(file, "is not a readable PNG image");
  }
  const int width = codec->dimensions().width();
  const int height = codec->dimensions().height();
  if (width < 1 || height < 1 || width > kSourceSide || height > kSourceSide) {
    return failure(file, "has unacceptable dimensions");
  }
  SkBitmap decoded;
  if (!decoded.tryAllocPixels(SkImageInfo::MakeN32Premul(width, height)) ||
      codec->getPixels(decoded.pixmap()) != SkCodec::kSuccess) {
    return failure(file, "cannot be decoded");
  }
  const int longer = std::max(width, height);
  if (longer > pixels) {
    SkBitmap scaled;
    if (!scaled.tryAllocPixels(SkImageInfo::MakeN32Premul(std::max(1, width * pixels / longer),
                                                          std::max(1, height * pixels / longer))) ||
        !decoded.pixmap().scalePixels(
            scaled.pixmap(), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear))) {
      return failure(file, "cannot be scaled");
    }
    decoded = std::move(scaled);
  }
  decoded.setImmutable();  // so that the image shares the pixels
  return decoded.asImage();
}

Result<sk_sp<SkImage>> drawSvg(const std::filesystem::path& file, const std::string& content,
                               int pixels, std::optional<SkColor> tint) {
  // librsvg would inflate compressed data, past the limit on the file's size.
  if (content.starts_with("\x1f\x8b")) {
    return failure(file, "is compressed");
  }
  GError* raised = nullptr;
  // Without a base file, librsvg loads no other file and nothing from a network.
  const foundation::GObjectPtr<RsvgHandle> handle(rsvg_handle_new_from_data(
      reinterpret_cast<const guint8*>(content.data()), content.size(), &raised));
  if (!handle) {
    return foundation::toError("icons: " + file.string(), foundation::GErrorPtr(raised));
  }
  if (tint) {
    std::array<char, 32> style{};
    const int length = std::snprintf(style.data(), style.size(), "svg{color:#%02x%02x%02x}",
                                     SkColorGetR(*tint), SkColorGetG(*tint), SkColorGetB(*tint));
    if (!rsvg_handle_set_stylesheet(handle.get(), reinterpret_cast<const guint8*>(style.data()),
                                    static_cast<gsize>(length), &raised)) {
      return foundation::toError("icons: " + file.string(), foundation::GErrorPtr(raised));
    }
  }
  const foundation::Handle<cairo_surface_t, cairo_surface_destroy> surface(
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, pixels));
  const foundation::Handle<cairo_t, cairo_destroy> context(cairo_create(surface.get()));
  const RsvgRectangle viewport = {0, 0, static_cast<double>(pixels), static_cast<double>(pixels)};
  if (!rsvg_handle_render_document(handle.get(), context.get(), &viewport, &raised)) {
    return foundation::toError("icons: " + file.string(), foundation::GErrorPtr(raised));
  }
  cairo_surface_flush(surface.get());
  if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
    return failure(file, "cannot be drawn");
  }
  // Cairo's ARGB32 is premultiplied BGRA in memory on a little-endian machine.
  const auto stride = static_cast<std::size_t>(cairo_image_surface_get_stride(surface.get()));
  return SkImages::RasterFromData(
      SkImageInfo::Make(pixels, pixels, kBGRA_8888_SkColorType, kPremul_SkAlphaType),
      SkData::MakeWithCopy(cairo_image_surface_get_data(surface.get()),
                           stride * static_cast<std::size_t>(pixels)),
      stride);
}

}  // namespace

Result<sk_sp<SkImage>> decodeIcon(const std::filesystem::path& file, int pixels,
                                  std::optional<SkColor> tint) {
  const int side = std::clamp(pixels, 1, kMaxPixels);
  const Result<std::string> content = read(file);
  if (!content) {
    return content.error();
  }
  if (file.extension() == ".png") {
    return decodePng(file, content.value(), side);
  }
  if (file.extension() == ".svg") {
    return drawSvg(file, content.value(), side, tint);
  }
  return failure(file, "is neither a PNG nor an SVG image");
}

}  // namespace veyrune::icons

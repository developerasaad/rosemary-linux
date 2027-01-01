// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Components/Thumbnails.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <memory>

#include "Foundation/UniqueFd.h"
#include "Services/Storage/Paths.h"
#include "include/codec/SkCodec.h"
#include "include/codec/SkEncodedOrigin.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::files {
namespace {

// 16 megapixels, 64 MB while decoding.
constexpr std::int64_t kMostDecoded = std::int64_t{16} << 20;

std::string readFile(const std::string& path) {
  // Non-blocking, so that a pipe named like an image stalls nothing.
  const foundation::UniqueFd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
  struct stat info{};
  if (!fd || fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
      static_cast<std::size_t>(info.st_size) > Thumbnails::kLargestFile) {
    return {};
  }
  std::string content(static_cast<std::size_t>(info.st_size), '\0');
  std::size_t done = 0;
  while (done < content.size()) {
    const ssize_t count = ::read(fd.get(), content.data() + done, content.size() - done);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      return {};
    }
    done += static_cast<std::size_t>(count);
  }
  return content;
}

// A square of the image's middle, upright, kPixels on a side.
sk_sp<SkImage> decode(const std::string& uri) {
  const std::optional<std::string> path = services::pathFromUri(uri);
  if (!path) {
    return nullptr;
  }
  const std::string content = readFile(*path);
  if (content.empty()) {
    return nullptr;
  }
  const std::unique_ptr<SkCodec> codec =
      SkCodec::MakeFromData(SkData::MakeWithoutCopy(content.data(), content.size()));
  if (!codec) {
    return nullptr;
  }
  const SkISize full = codec->dimensions();
  if (full.width() < 1 || full.height() < 1 || full.width() > Thumbnails::kLargestSide ||
      full.height() > Thumbnails::kLargestSide) {
    return nullptr;
  }
  // JPEG decodes at a fraction of its size, which saves most of the memory.
  const float wanted = static_cast<float>(Thumbnails::kPixels) /
                       static_cast<float>(std::min(full.width(), full.height()));
  const SkISize scaled = codec->getScaledDimensions(std::min(wanted, 1.0F));
  // Images that cannot be decoded smaller and are huge are left without one.
  if (static_cast<std::int64_t>(scaled.width()) * scaled.height() > kMostDecoded) {
    return nullptr;
  }
  SkBitmap decoded;
  if (!decoded.tryAllocPixels(SkImageInfo::MakeN32Premul(scaled.width(), scaled.height()))) {
    return nullptr;
  }
  const SkCodec::Result result = codec->getPixels(decoded.pixmap());
  if (result != SkCodec::kSuccess && result != SkCodec::kIncompleteInput) {
    return nullptr;
  }
  decoded.setImmutable();
  SkBitmap square;
  if (!square.tryAllocPixels(
          SkImageInfo::MakeN32Premul(Thumbnails::kPixels, Thumbnails::kPixels))) {
    return nullptr;
  }
  square.eraseColor(SK_ColorTRANSPARENT);
  SkCanvas canvas(square);
  const float side = static_cast<float>(std::min(scaled.width(), scaled.height()));
  const float scale = static_cast<float>(Thumbnails::kPixels) / side;
  const float half = static_cast<float>(Thumbnails::kPixels) / 2;
  // Turned about the middle as the camera held it, then filled.
  SkMatrix origin = SkEncodedOriginToMatrix(codec->getOrigin(), scaled.width(), scaled.height());
  SkRect upright = SkRect::MakeIWH(scaled.width(), scaled.height());
  origin.mapRect(&upright);
  canvas.translate(half, half);
  canvas.scale(scale, scale);
  canvas.translate(-upright.centerX(), -upright.centerY());
  canvas.concat(origin);
  canvas.drawImage(decoded.asImage(), 0, 0,
                   SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
  square.setImmutable();
  return square.asImage();
}

}  // namespace

bool Thumbnails::supports(const std::string& mime) {
  return mime == "image/jpeg" || mime == "image/png" || mime == "image/bmp";
}

sk_sp<SkImage> Thumbnails::get(const std::string& uri, std::int64_t modified) {
  const Key key{uri, modified};
  if (const auto found = images_.find(key); found != images_.end()) {
    recent_.remove(key);
    recent_.push_front(key);
    return found->second;
  }
  if (std::find(wanted_.begin(), wanted_.end(), key) == wanted_.end()) {
    wanted_.push_back(key);
    // Rows scrolled past long ago are not decoded.
    if (wanted_.size() > kKept) {
      wanted_.pop_front();
    }
    next();
  }
  return nullptr;
}

void Thumbnails::next() {
  if (decoding_ || wanted_.empty()) {
    return;
  }
  decoding_ = true;
  // The latest asked for is what is on the screen now.
  const Key key = wanted_.back();
  services::runInThread<sk_sp<SkImage>>(
      cancellable_.get(), [uri = key.first] { return decode(uri); },
      [this, key](sk_sp<SkImage>& image) {
        decoding_ = false;
        std::erase(wanted_, key);
        images_[key] = image;
        recent_.push_front(key);
        while (recent_.size() > kKept) {
          images_.erase(recent_.back());
          recent_.pop_back();
        }
        if (image && ready_) {
          ready_();
        }
        next();
      });
}

}  // namespace veyrune::files

// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <glib.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <utility>
#include <vector>

#include "Foundation/Handle.h"
#include "Foundation/UniqueFd.h"
#include "Graphics/Renderer.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"

namespace veyrune::graphics {
namespace {

// Buffers of one surface; a compositor holds at most two at a time.
constexpr std::size_t kMaxBuffers = 3;

struct ShmBuffer {
  ShmBuffer() = default;
  ShmBuffer(const ShmBuffer&) = delete;
  ShmBuffer& operator=(const ShmBuffer&) = delete;
  ~ShmBuffer() {
    surface.reset();
    if (data) {
      munmap(data, size);
    }
  }

  void* data = nullptr;
  std::size_t size = 0;
  foundation::Handle<wl_buffer, wl_buffer_destroy> buffer;
  sk_sp<SkSurface> surface;
  bool busy = false;          // the compositor has not released it
  std::uint64_t shownAt = 0;  // the frame that last showed it, 0 for never
};

class ShmTarget final : public RenderTarget {
 public:
  ShmTarget(wl_shm* shm, wl_surface* surface, SkISize pixels)
      : shm_(shm), surface_(surface), pixels_(pixels) {}

  void resize(SkISize pixels) override {
    pixels_ = pixels;
    buffers_.clear();
    current_ = nullptr;
  }

  foundation::Result<Buffer> begin() override {
    current_ = nullptr;
    // The most recently shown free buffer needs the least repainting.
    for (const auto& buffer : buffers_) {
      if (!buffer->busy && (!current_ || buffer->shownAt > current_->shownAt)) {
        current_ = buffer.get();
      }
    }
    if (!current_) {
      if (buffers_.size() >= kMaxBuffers) {
        return Buffer{};
      }
      auto created = allocate();
      if (!created) {
        return created.error();
      }
      current_ = created.value().get();
      buffers_.push_back(std::move(created).value());
    }
    const int age = current_->shownAt ? static_cast<int>(frames_ + 1 - current_->shownAt) : 0;
    return Buffer{current_->surface.get(), age};
  }

  foundation::Result<void> present(const SkRegion& damage) override {
    current_->busy = true;
    current_->shownAt = ++frames_;
    wl_surface_attach(surface_, current_->buffer.get(), 0, 0);
    for (SkRegion::Iterator it(damage); !it.done(); it.next()) {
      const SkIRect& rect = it.rect();
      wl_surface_damage_buffer(surface_, rect.left(), rect.top(), rect.width(), rect.height());
    }
    wl_surface_commit(surface_);
    return {};
  }

 private:
  foundation::Result<std::unique_ptr<ShmBuffer>> allocate() {
    const int stride = pixels_.width() * 4;
    auto result = std::make_unique<ShmBuffer>();
    result->size = static_cast<std::size_t>(stride) * static_cast<std::size_t>(pixels_.height());
    const foundation::UniqueFd fd(memfd_create("veyrune-buffer", MFD_CLOEXEC));
    if (!fd || ftruncate(fd.get(), static_cast<off_t>(result->size)) != 0) {
      return foundation::Error{"shm", g_strerror(errno)};
    }
    void* data = mmap(nullptr, result->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd.get(), 0);
    if (data == reinterpret_cast<void*>(-1)) {  // MAP_FAILED, without its C cast
      return foundation::Error{"shm", g_strerror(errno)};
    }
    result->data = data;
    wl_shm_pool* pool = wl_shm_create_pool(shm_, fd.get(), static_cast<std::int32_t>(result->size));
    result->buffer.reset(wl_shm_pool_create_buffer(pool, 0, pixels_.width(), pixels_.height(),
                                                   stride, WL_SHM_FORMAT_ARGB8888));
    wl_shm_pool_destroy(pool);
    static const wl_buffer_listener listener = {
        .release = [](void* user, wl_buffer*) { static_cast<ShmBuffer*>(user)->busy = false; }};
    wl_buffer_add_listener(result->buffer.get(), &listener, result.get());
    // ARGB8888 is BGRA in memory on a little-endian machine.
    result->surface =
        SkSurfaces::WrapPixels(SkImageInfo::Make(pixels_.width(), pixels_.height(),
                                                 kBGRA_8888_SkColorType, kPremul_SkAlphaType),
                               data, static_cast<std::size_t>(stride));
    if (!result->surface) {
      return foundation::Error{"skia", "cannot create a raster surface"};
    }
    return result;
  }

  wl_shm* shm_;
  wl_surface* surface_;
  SkISize pixels_;
  std::vector<std::unique_ptr<ShmBuffer>> buffers_;
  ShmBuffer* current_ = nullptr;
  std::uint64_t frames_ = 0;
};

class ShmRenderer final : public Renderer {
 public:
  explicit ShmRenderer(wl_shm* shm) : shm_(shm) {}

  foundation::Result<std::unique_ptr<RenderTarget>> createTarget(wl_surface* surface,
                                                                 SkISize pixels) override {
    return std::unique_ptr<RenderTarget>(std::make_unique<ShmTarget>(shm_, surface, pixels));
  }

 private:
  wl_shm* shm_;
};

}  // namespace

std::unique_ptr<Renderer> createShmRenderer(wl_shm* shm) {
  return std::make_unique<ShmRenderer>(shm);
}

}  // namespace veyrune::graphics

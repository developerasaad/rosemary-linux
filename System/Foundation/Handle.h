// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <glib-object.h>

#include <memory>

namespace veyrune::foundation {

// Frees a resource of a C library with the function that the library provides.
template <auto Free>
struct Deleter {
  template <typename T>
  void operator()(T* resource) const {
    Free(resource);
  }
};

// Unique ownership of a C resource, such as Handle<wl_surface, wl_surface_destroy>.
template <typename T, auto Free>
using Handle = std::unique_ptr<T, Deleter<Free>>;

// One reference to a GObject. Other holders of references keep the object alive.
template <typename T>
using GObjectPtr = Handle<T, g_object_unref>;

using GCharPtr = Handle<char, g_free>;
using GErrorPtr = Handle<GError, g_error_free>;
using GVariantPtr = Handle<GVariant, g_variant_unref>;

}  // namespace veyrune::foundation

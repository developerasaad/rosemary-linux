// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Sample screens made of the interface's controls, for the reference images and
// the touch target test. They are not the Shell's screens.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"

namespace veyrune::toolkit {

struct Screen {
  std::string name;
  std::unique_ptr<View> root;
  // The field to show focused, if the screen has one.
  TextField* field = nullptr;
};

// A placeholder application icon, in place of an image from an icon theme.
sk_sp<SkImage> sampleIcon(SkColor color, int shape);

std::vector<Screen> sampleScreens(const Appearance& appearance);

}  // namespace veyrune::toolkit

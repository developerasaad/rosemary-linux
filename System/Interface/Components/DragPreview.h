// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The pictures that follow a finger: items as the icon of the first with their
// number, and text as a short line.

#pragma once

#include <cstddef>
#include <string>

#include "Interface/Toolkit/Drag.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {

void setItemPreview(DragContent& content, sk_sp<SkImage> icon, std::size_t count,
                    const Appearance& appearance);
void setTextPreview(DragContent& content, const std::string& text, const Appearance& appearance);

}  // namespace veyrune::toolkit

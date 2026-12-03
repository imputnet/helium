// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

#include "third_party/blink/renderer/core/core_export.h"
#include "third_party/blink/renderer/core/execution_context/execution_context.h"
#include "third_party/blink/renderer/platform/graphics/static_bitmap_image.h"

namespace blink {

class ImageData;

class CORE_EXPORT CanvasNoisingHelper {
 public:
  // If allowed, performs noising on a copy of the snapshot StaticBitmapImage
  // and modifies it in place. Returns true if noise was applied.
  static bool MaybeNoiseSnapshot(ExecutionContext* execution_context,
                                 scoped_refptr<StaticBitmapImage>& snapshot);

  // If allowed, performs noising in place on RGBA ImageData readbacks of
  // |snapshot|. Returns true if noise was applied.
  static bool MaybeNoiseImageData(ExecutionContext* execution_context,
                                  StaticBitmapImage& snapshot,
                                  ImageData* image_data,
                                  int source_x,
                                  int source_y);

 private:
  CanvasNoisingHelper() = delete;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

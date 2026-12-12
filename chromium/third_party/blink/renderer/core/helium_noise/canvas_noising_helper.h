// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

#include <cstdint>

#include "cc/paint/paint_record.h"
#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class ExecutionContext;

// Per-site noise on the edges of text glyphs drawn for surfaces that script
// can read.
class CORE_EXPORT CanvasNoisingHelper {
 public:
  // Returns the seed for glyph noise in |execution_context|, or 0 for none.
  static uint32_t CoverageNoiseSeed(ExecutionContext* execution_context);

  // Returns |record| with the glyphs it draws noised by |seed|. A zero seed
  // returns it unchanged.
  static cc::PaintRecord WithCoverageNoise(cc::PaintRecord record,
                                           uint32_t seed);
  static cc::PaintRecord WithCoverageNoise(cc::PaintRecord record,
                                           ExecutionContext* execution_context);

  // Whether 2D canvases in |execution_context| draw in software, where the
  // GPU has no say in the pixels.
  static bool DrawsInSoftware(ExecutionContext* execution_context);

 private:
  CanvasNoisingHelper() = delete;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

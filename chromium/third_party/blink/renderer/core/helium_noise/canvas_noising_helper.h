// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

#include <cstddef>
#include <cstdint>

#include "base/containers/span.h"
#include "base/memory/scoped_refptr.h"
#include "cc/paint/paint_record.h"
#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class ExecutionContext;
class StaticBitmapImage;

// Per-site noise on the edges of text glyphs drawn for surfaces that script
// can read.
class CORE_EXPORT CanvasNoisingHelper {
 public:
  // How pixels that were read back are laid out.
  struct ReadbackFormat {
    // The bytes of a pixel, and of each of its components.
    size_t pixel_bytes = 4;
    size_t component_bytes = 1;
    // How many components get noise, from the first on: alpha gets none.
    size_t noised_components = 3;
    // The bits of a component that a step of noise may change.
    uint32_t mask = 0xFF;
    // The exponent bits of a float, whose zero, infinite and NaN values get no
    // noise. Zero for integers.
    uint32_t exponent_mask = 0;
  };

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

  // Returns the seed for noise on what |execution_context| reads back from
  // WebGL, or 0 for none.
  static uint64_t ReadbackNoiseSeed(ExecutionContext* execution_context);

  // Noises |pixels|, with rows |row_bytes| apart, in place. |surroundings|
  // holds the same |width| by |height| pixels inside a border of one pixel,
  // tightly packed. A pixel's noise is keyed on the nine pixels around it, so
  // it does not depend on which part of a picture is read, and flat areas stay
  // exact.
  static void NoiseReadback(base::span<const uint8_t> surroundings,
                            base::span<uint8_t> pixels,
                            size_t row_bytes,
                            int width,
                            int height,
                            uint64_t seed,
                            const ReadbackFormat& format);

  // Moves the float in |word| one step up or down, keyed on its value.
  static void NoiseFloat(base::span<uint8_t, 4> word, uint64_t seed);

  // Returns |image| with readback noise for |execution_context|.
  static scoped_refptr<StaticBitmapImage> WithReadbackNoise(
      scoped_refptr<StaticBitmapImage> image,
      ExecutionContext* execution_context);

 private:
  CanvasNoisingHelper() = delete;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_CANVAS_NOISING_HELPER_H_

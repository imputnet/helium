// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/canvas_noising_helper.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/check_op.h"
#include "base/feature_list.h"
#include "base/hash/hash.h"
#include "base/numerics/byte_conversions.h"
#include "base/numerics/safe_conversions.h"
#include "cc/paint/paint_op.h"
#include "cc/paint/paint_op_buffer.h"
#include "components/viz/common/resources/shared_image_format_utils.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/renderer/core/execution_context/execution_context.h"
#include "third_party/blink/renderer/core/helium_noise/noise_level.h"
#include "third_party/blink/renderer/platform/graphics/static_bitmap_image.h"
#include "third_party/blink/renderer/platform/graphics/unaccelerated_static_bitmap_image.h"
#include "third_party/blink/renderer/platform/wtf/vector.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/gfx/skia_span_util.h"

namespace blink {

namespace {

constexpr uint64_t kClearPixel = 0;

// A pixel as one number: its bytes where they fit, else a hash of them, and
// zero only for a pixel of zeros.
uint64_t PixelValue(base::span<const uint8_t> pixel) {
  if (pixel.size() == sizeof(uint32_t)) {
    return base::U32FromLittleEndian(pixel.first<sizeof(uint32_t)>());
  }
  if (std::ranges::count(pixel, 0) == std::ranges::ssize(pixel)) {
    return kClearPixel;
  }
  return base::FastHash(pixel) | 1;
}

uint64_t MixPixel(uint64_t pixel) {
  uint64_t mixed = (pixel + 1) * 0x9E3779B97F4A7C15;
  mixed ^= mixed >> 29;
  return mixed * 0xBF58476D1CE4E5B9;
}

uint32_t LoadComponent(base::span<const uint8_t> component) {
  switch (component.size()) {
    case 1:
      return component[0];
    case 2:
      return base::U16FromLittleEndian(component.first<2>());
    default:
      return base::U32FromLittleEndian(component.first<4>());
  }
}

void StoreComponent(base::span<uint8_t> component, uint32_t value) {
  switch (component.size()) {
    case 1:
      component[0] = static_cast<uint8_t>(value);
      break;
    case 2:
      component.first<2>().copy_from(
          base::U16ToLittleEndian(static_cast<uint16_t>(value)));
      break;
    default:
      component.first<4>().copy_from(base::U32ToLittleEndian(value));
      break;
  }
}

// Moves the masked bits of |component| one step |up| or down, without wrapping
// around or turning the largest positive integer into a negative one.
void StepComponent(base::span<uint8_t> component,
                   const CanvasNoisingHelper::ReadbackFormat& format,
                   bool up) {
  const uint32_t value = LoadComponent(component);
  const uint32_t sign = uint32_t{1} << (component.size() * 8 - 1);
  if (format.exponent_mask != 0 &&
      ((value & ~sign) == 0 ||
       (value & format.exponent_mask) == format.exponent_mask)) {
    return;
  }

  const uint32_t unit = format.mask & (~format.mask + 1);
  const uint32_t field = value & format.mask;
  if (field == format.mask || field == (format.mask >> 1)) {
    up = false;
  } else if (field == 0 || field == (format.mask >> 1) + unit) {
    up = true;
  }
  StoreComponent(component,
                 (value & ~format.mask) | (up ? field + unit : field - unit));
}

}  // namespace

// static
uint32_t CanvasNoisingHelper::CoverageNoiseSeed(
    ExecutionContext* execution_context) {
  if (!base::FeatureList::IsEnabled(features::kHeliumNoiseCanvas) ||
      !execution_context ||
      !execution_context->GetHeliumNoiseTokens().contains(
          HeliumNoiseFeature::kCanvas)) {
    return 0;
  }

  const uint64_t token = execution_context->GetHeliumNoiseTokens()
                             .at(HeliumNoiseFeature::kCanvas)
                             .Value();
  const uint32_t seed = static_cast<uint32_t>(token ^ (token >> 32));
  return seed ? seed : 1;
}

// static
cc::PaintRecord CanvasNoisingHelper::WithCoverageNoise(cc::PaintRecord record,
                                                       uint32_t seed) {
  if (!seed) {
    return record;
  }

  cc::PaintOpBuffer buffer;
  buffer.push<cc::DrawRecordOp>(std::move(record), /*local_ctm=*/true, seed);
  return buffer.ReleaseAsRecord();
}

// static
cc::PaintRecord CanvasNoisingHelper::WithCoverageNoise(
    cc::PaintRecord record,
    ExecutionContext* execution_context) {
  return WithCoverageNoise(std::move(record),
                           CoverageNoiseSeed(execution_context));
}

// static
bool CanvasNoisingHelper::DrawsInSoftware(ExecutionContext* execution_context) {
  return base::FeatureList::IsEnabled(features::kHeliumNoiseCanvas) &&
         HeliumNoiseStrict(execution_context);
}

// static
uint64_t CanvasNoisingHelper::ReadbackNoiseSeed(
    ExecutionContext* execution_context) {
  if (!DrawsInSoftware(execution_context) ||
      !execution_context->GetHeliumNoiseTokens().contains(
          HeliumNoiseFeature::kCanvas)) {
    return 0;
  }

  const uint64_t token = execution_context->GetHeliumNoiseTokens()
                             .at(HeliumNoiseFeature::kCanvas)
                             .Value();
  return token ? token : 1;
}

// static
void CanvasNoisingHelper::NoiseReadback(base::span<const uint8_t> surroundings,
                                        base::span<uint8_t> pixels,
                                        size_t row_bytes,
                                        int width,
                                        int height,
                                        uint64_t seed,
                                        const ReadbackFormat& format) {
  const size_t columns = base::checked_cast<size_t>(width);
  const size_t rows = base::checked_cast<size_t>(height);
  const size_t surroundings_row_bytes = (columns + 2) * format.pixel_bytes;
  CHECK_EQ(surroundings.size(), surroundings_row_bytes * (rows + 2));

  std::array<uint8_t, 3 * sizeof(uint64_t)> key;
  base::span(key).first<sizeof(seed)>().copy_from(
      base::U64ToLittleEndian(seed));

  for (size_t y = 0; y < rows; ++y) {
    for (size_t x = 0; x < columns; ++x) {
      const base::span<uint8_t> pixel = pixels.subspan(
          y * row_bytes + x * format.pixel_bytes, format.pixel_bytes);
      const uint64_t center = PixelValue(surroundings.subspan(
          (y + 1) * surroundings_row_bytes + (x + 1) * format.pixel_bytes,
          format.pixel_bytes));
      if (center == kClearPixel || PixelValue(pixel) != center) {
        continue;
      }

      // Summed up whatever their order, so that a flipped copy of a picture
      // gets the same noise.
      uint64_t around = 0;
      bool flat = true;
      for (size_t row = 0; row < 3; ++row) {
        for (size_t column = 0; column < 3; ++column) {
          const uint64_t neighbor = PixelValue(
              surroundings.subspan((y + row) * surroundings_row_bytes +
                                       (x + column) * format.pixel_bytes,
                                   format.pixel_bytes));
          // Nothing is drawn there, or it lies outside the framebuffer.
          if (neighbor == kClearPixel) {
            continue;
          }
          flat = flat && neighbor == center;
          around += MixPixel(neighbor);
        }
      }
      if (flat) {
        continue;
      }

      base::span(key).subspan<sizeof(seed), sizeof(around)>().copy_from(
          base::U64ToLittleEndian(around));
      base::span(key).last<sizeof(center)>().copy_from(
          base::U64ToLittleEndian(center));
      const size_t hash = base::FastHash(key);
      for (size_t i = 0; i < format.noised_components; ++i) {
        StepComponent(
            pixel.subspan(i * format.component_bytes, format.component_bytes),
            format, (hash >> i) & 1);
      }
    }
  }
}

// static
void CanvasNoisingHelper::NoiseFloat(base::span<uint8_t, 4> word,
                                     uint64_t seed) {
  static constexpr ReadbackFormat kFloat = {.pixel_bytes = 4,
                                            .component_bytes = 4,
                                            .noised_components = 1,
                                            .mask = 0x7FFFFF,
                                            .exponent_mask = 0x7F800000};
  StepComponent(word, kFloat, MixPixel(seed ^ LoadComponent(word)) >> 63);
}

// static
scoped_refptr<StaticBitmapImage> CanvasNoisingHelper::WithReadbackNoise(
    scoped_refptr<StaticBitmapImage> image,
    ExecutionContext* execution_context) {
  const uint64_t seed = ReadbackNoiseSeed(execution_context);
  if (!seed || !image) {
    return image;
  }

  // Half floats for a canvas that holds them, else bytes.
  const bool half_floats =
      viz::ToClosestSkColorType(image->GetSharedImageFormat()) ==
      kRGBA_F16_SkColorType;
  const ReadbackFormat format = half_floats
                                    ? ReadbackFormat{.pixel_bytes = 8,
                                                     .component_bytes = 2,
                                                     .mask = 0x03FF,
                                                     .exponent_mask = 0x7C00}
                                    : ReadbackFormat();
  const SkImageInfo info = SkImageInfo::Make(
      image->width(), image->height(),
      half_floats ? kRGBA_F16_SkColorType : kRGBA_8888_SkColorType,
      kUnpremul_SkAlphaType, image->GetColorSpace().ToSkColorSpace());
  SkBitmap bitmap;
  if (!bitmap.tryAllocPixels(info) ||
      !image->PaintImageForCurrentFrame().readPixels(info, bitmap.getPixels(),
                                                     bitmap.rowBytes(), 0, 0)) {
    return image;
  }

  const base::span<uint8_t> pixels =
      gfx::SkPixmapToWritableSpan(bitmap.pixmap());
  const size_t row_bytes =
      base::checked_cast<size_t>(info.width()) * format.pixel_bytes;
  const size_t surroundings_row_bytes = row_bytes + 2 * format.pixel_bytes;
  Vector<uint8_t> surroundings(base::checked_cast<wtf_size_t>(
      surroundings_row_bytes *
      (base::checked_cast<size_t>(info.height()) + 2)));
  for (int y = 0; y < info.height(); ++y) {
    base::span(surroundings)
        .subspan((y + 1) * surroundings_row_bytes + format.pixel_bytes,
                 row_bytes)
        .copy_from(pixels.subspan(y * bitmap.rowBytes(), row_bytes));
  }
  NoiseReadback(surroundings, pixels, bitmap.rowBytes(), info.width(),
                info.height(), seed, format);

  return UnacceleratedStaticBitmapImage::Create(bitmap.asImage(),
                                                image->Orientation());
}

}  // namespace blink

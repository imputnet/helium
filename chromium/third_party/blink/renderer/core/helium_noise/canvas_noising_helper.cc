// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/canvas_noising_helper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "base/check_op.h"
#include "base/containers/span.h"
#include "base/memory/scoped_refptr.h"
#include "base/numerics/byte_conversions.h"
#include "base/numerics/safe_conversions.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/renderer/core/execution_context/execution_context.h"
#include "third_party/blink/renderer/core/helium_noise/helium_noise_hash.h"
#include "third_party/blink/renderer/core/html/canvas/image_data.h"
#include "third_party/blink/renderer/platform/graphics/static_bitmap_image.h"
#include "third_party/blink/renderer/platform/graphics/unaccelerated_static_bitmap_image.h"
#include "third_party/blink/renderer/platform/wtf/vector.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "third_party/skia/src/core/SkHalf.h"
#include "third_party/skia/src/core/SkVx.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/skia_span_util.h"

namespace blink {

namespace {

// Tuning parameters.
constexpr int kMaxSharedRgbNoise = 1;
constexpr int kMaxIndependentRgbNoise = 1;
constexpr int kMaxAlphaNoise = 1;
// Treat a 3x3 neighborhood as smooth when every RGB channel stays within this
// range. Smooth regions show structured noise much more readily than edges.
constexpr uint8_t kSmoothNeighborhoodRgbRange = 2u;
// Smooth RGB noise is sparse: 4 means roughly one in four smooth pixels is
// changed. Lower values are stronger; higher values are less visible.
constexpr int kSmoothRgbNoiseFrequency = 4;

// Pixel layout and derived constants.
constexpr uint8_t kChannelsPerPixel = 4u;
constexpr size_t kHalfFloatPixelBytes = kChannelsPerPixel * sizeof(SkHalf);
constexpr size_t kFloatPixelBytes = kChannelsPerPixel * sizeof(float);
constexpr size_t kRgbChannelsPerPixel = 3u;
using RgbBytes = std::array<uint8_t, kRgbChannelsPerPixel>;
using RgbNoise = std::array<int, kRgbChannelsPerPixel>;
constexpr RgbBytes kMinRgbInitialValue = {255u, 255u, 255u};
constexpr RgbBytes kMaxRgbInitialValue = {0u, 0u, 0u};
constexpr float kFloatChannelScale = 1.0f / 255.0f;

int GetSignedNoiseValue(HeliumNoiseHash& token_hash, int max_abs_noise) {
  if (max_abs_noise <= 0) {
    return 0;
  }
  return token_hash.GetValueBelow(max_abs_noise * 2 + 1) - max_abs_noise;
}

int GetNonZeroSignedNoiseValue(HeliumNoiseHash& token_hash) {
  return token_hash.GetValueBelow(2) == 0 ? -1 : 1;
}

RgbNoise GetSmoothRgbNoiseVector(HeliumNoiseHash& content_hash,
                                 HeliumNoiseHash& coordinate_hash) {
  // Dense per-channel noise is visible on flat fills and slow gradients. For
  // those pixels, only change one RGB channel on a sparse coordinate-selected
  // subset.
  if (coordinate_hash.GetValueBelow(kSmoothRgbNoiseFrequency) != 0) {
    return {0, 0, 0};
  }

  RgbNoise noise = {0, 0, 0};
  noise[content_hash.GetValueBelow(3)] =
      GetNonZeroSignedNoiseValue(content_hash);
  return noise;
}

RgbNoise GetFullRgbNoiseVector(HeliumNoiseHash& content_hash,
                               HeliumNoiseHash& coordinate_hash) {
  RgbNoise noise = {0, 0, 0};
  for (int& channel_noise : noise) {
    channel_noise =
        GetNonZeroSignedNoiseValue(content_hash) +
        GetSignedNoiseValue(coordinate_hash, kMaxIndependentRgbNoise);
  }
  return noise;
}

RgbNoise GetRgbNoiseVector(HeliumNoiseHash& content_hash,
                           HeliumNoiseHash& coordinate_hash,
                           bool smooth_neighborhood) {
  return smooth_neighborhood
             ? GetSmoothRgbNoiseVector(content_hash, coordinate_hash)
             : GetFullRgbNoiseVector(content_hash, coordinate_hash);
}

uint64_t MixCanvasCoordinateSeed(uint64_t value) {
  // SplitMix64 finalizer. This is not cryptographic; it just avalanches nearby
  // coordinates so low-amplitude noise does not form visible axis-aligned
  // bands.
  value ^= value >> 30;
  value *= 0xbf58476d1ce4e5b9ULL;
  value ^= value >> 27;
  value *= 0x94d049bb133111ebULL;
  value ^= value >> 31;
  return value;
}

size_t CheckedPixelStorageSize(const int width,
                               const int height,
                               const size_t bytes_per_channel) {
  base::CheckedNumeric<size_t> size = base::checked_cast<size_t>(width);
  size *= base::checked_cast<size_t>(height);
  size *= kChannelsPerPixel;
  size *= bytes_per_channel;
  return size.ValueOrDie();
}

void HeliumNoisePixel(base::span<uint8_t, kChannelsPerPixel> pixel,
                      HeliumNoiseHash& coordinate_hash,
                      const RgbNoise& rgb_noise) {
  for (size_t i = 0; i < kChannelsPerPixel; ++i) {
    int channel_value = pixel[i];

    const bool is_alpha = i == kChannelsPerPixel - 1;

    // Keep alpha limits stable.
    if (is_alpha && (channel_value == 0 || channel_value == 255)) {
      pixel[i] = base::checked_cast<uint8_t>(channel_value);
      continue;
    }

    const int maxNoisePerChannel =
        is_alpha ? kMaxAlphaNoise
                 : kMaxSharedRgbNoise + kMaxIndependentRgbNoise;

    // Clamp min- and maxNoisedVal to [0, 255] and [1, 255] for the alpha
    // channel if it was non-zero before.
    const int lowerLimit = (is_alpha && channel_value > 0) ? 1 : 0;
    int minNoisedVal = std::max(lowerLimit, channel_value - maxNoisePerChannel);
    int maxNoisedVal = std::min(255, channel_value + maxNoisePerChannel);

    int noise = 0;
    if (is_alpha) {
      noise = GetSignedNoiseValue(coordinate_hash, kMaxAlphaNoise);
    } else {
      noise = rgb_noise[i];
    }

    const int noised_value =
        std::clamp(channel_value + noise, minNoisedVal, maxNoisedVal);
    pixel[i] = base::checked_cast<uint8_t>(noised_value);
  }
}

uint8_t QuantizeFloatChannel(float channel_value) {
  if (!std::isfinite(channel_value)) {
    return 0;
  }

  return base::checked_cast<uint8_t>(
      std::clamp(std::lround(channel_value * 255.0f), 0L, 255L));
}

std::array<uint8_t, 4u> QuantizeFloatPixel(
    base::span<const float, kChannelsPerPixel> pixel) {
  return {QuantizeFloatChannel(pixel[0]), QuantizeFloatChannel(pixel[1]),
          QuantizeFloatChannel(pixel[2]), QuantizeFloatChannel(pixel[3])};
}

uint32_t QuantizedFloatPixelValue(
    base::span<const float, kChannelsPerPixel> pixel) {
  std::array<uint8_t, kChannelsPerPixel> quantized_pixel =
      QuantizeFloatPixel(pixel);
  return base::U32FromLittleEndian(base::span(quantized_pixel));
}

void HeliumNoiseFloatPixel(base::span<float, kChannelsPerPixel> pixel,
                           HeliumNoiseHash& coordinate_hash,
                           const RgbNoise& rgb_noise) {
  for (size_t i = 0; i < kChannelsPerPixel; ++i) {
    float channel_value = pixel[i];
    if (!std::isfinite(channel_value)) {
      continue;
    }

    const bool is_alpha = i == kChannelsPerPixel - 1;

    // Keep alpha limits stable.
    if (is_alpha && (channel_value <= 0.0f || channel_value >= 1.0f)) {
      pixel[i] = std::clamp(channel_value, 0.0f, 1.0f);
      continue;
    }

    int noise = 0;
    if (is_alpha) {
      noise = GetSignedNoiseValue(coordinate_hash, kMaxAlphaNoise);
    } else {
      noise = rgb_noise[i];
    }

    const float lower_limit =
        is_alpha && channel_value > 0.0f ? kFloatChannelScale : 0.0f;
    const float upper_limit =
        is_alpha ? 1.0f : std::numeric_limits<float>::max();
    pixel[i] = std::clamp(channel_value + noise * kFloatChannelScale,
                          lower_limit, upper_limit);
  }
}

// Returns the bytes of the pixel at |index| of a buffer of |kPixelBytes|-sized
// pixels.
template <size_t kPixelBytes>
base::span<uint8_t, kPixelBytes> GetPixel(base::span<uint8_t> pixels,
                                          size_t index) {
  return pixels.subspan(index * kPixelBytes).first<kPixelBytes>();
}

// skvx loads and stores whole vectors with an unaligned memcpy, so a pixel's
// bytes can be read and written in place.
static_assert(sizeof(skvx::half4) == kHalfFloatPixelBytes);
static_assert(sizeof(skvx::float4) == kFloatPixelBytes);

std::array<float, kChannelsPerPixel> LoadHalfFloatPixel(
    base::span<const uint8_t, kHalfFloatPixelBytes> bytes) {
  skvx::float4 float_pixel = skvx::from_half(skvx::half4::Load(bytes.data()));
  return {float_pixel[0], float_pixel[1], float_pixel[2], float_pixel[3]};
}

void StoreHalfFloatPixel(base::span<uint8_t, kHalfFloatPixelBytes> destination,
                         const std::array<float, kChannelsPerPixel>& pixel) {
  skvx::float4 float_pixel = {std::isnan(pixel[0]) ? 0.0f : pixel[0],
                              std::isnan(pixel[1]) ? 0.0f : pixel[1],
                              std::isnan(pixel[2]) ? 0.0f : pixel[2],
                              std::isnan(pixel[3]) ? 0.0f : pixel[3]};
  skvx::half4 half_pixel = skvx::to_half(float_pixel);
  for (int i = 0; i < kChannelsPerPixel; ++i) {
    if (std::isnan(pixel[i])) {
      half_pixel[i] = SK_HalfNaN;
    }
  }
  half_pixel.store(destination.data());
}

std::array<float, kChannelsPerPixel> LoadFloatPixel(
    base::span<const uint8_t, kFloatPixelBytes> bytes) {
  skvx::float4 float_pixel = skvx::float4::Load(bytes.data());
  return {float_pixel[0], float_pixel[1], float_pixel[2], float_pixel[3]};
}

void StoreFloatPixel(base::span<uint8_t, kFloatPixelBytes> destination,
                     const std::array<float, kChannelsPerPixel>& pixel) {
  skvx::float4(pixel[0], pixel[1], pixel[2], pixel[3])
      .store(destination.data());
}

// Quantizes |pixels| of |color_type|, tightly packed with 4 channels per
// pixel, to RGBA8 values, so that noise is computed the same way for every
// format.
Vector<uint32_t> QuantizePixels(SkColorType color_type,
                                base::span<const uint8_t> pixels) {
  Vector<uint32_t> quantized;
  switch (color_type) {
    case kRGBA_8888_SkColorType:
    case kBGRA_8888_SkColorType:
      quantized.reserve(
          base::checked_cast<wtf_size_t>(pixels.size() / kChannelsPerPixel));
      for (size_t i = 0; i < pixels.size(); i += kChannelsPerPixel) {
        quantized.push_back(base::U32FromLittleEndian(
            pixels.subspan(i).first<kChannelsPerPixel>()));
      }
      break;
    case kRGBA_F16_SkColorType:
      quantized.reserve(
          base::checked_cast<wtf_size_t>(pixels.size() / kHalfFloatPixelBytes));
      for (size_t i = 0; i < pixels.size(); i += kHalfFloatPixelBytes) {
        std::array<float, kChannelsPerPixel> pixel =
            LoadHalfFloatPixel(pixels.subspan(i).first<kHalfFloatPixelBytes>());
        quantized.push_back(QuantizedFloatPixelValue(base::span(pixel)));
      }
      break;
    case kRGBA_F32_SkColorType:
      quantized.reserve(
          base::checked_cast<wtf_size_t>(pixels.size() / kFloatPixelBytes));
      for (size_t i = 0; i < pixels.size(); i += kFloatPixelBytes) {
        std::array<float, kChannelsPerPixel> pixel =
            LoadFloatPixel(pixels.subspan(i).first<kFloatPixelBytes>());
        quantized.push_back(QuantizedFloatPixelValue(base::span(pixel)));
      }
      break;
    default:
      NOTREACHED() << "Unsupported canvas color type for noising: "
                   << static_cast<int>(color_type);
  }
  return quantized;
}

// The unnoised canvas pixels that noise is computed from. Noise for a pixel
// depends on its 3x3 neighborhood on the canvas, clamped to the canvas bounds,
// so a pixel gets the same noise no matter which part of the canvas is read.
// Returns the index of the pixel at |x|, |y| in canvas coordinates within a
// buffer that covers |rect|.
wtf_size_t PixelIndex(const gfx::Rect& rect, int x, int y) {
  DCHECK(rect.Contains(x, y));
  return base::checked_cast<wtf_size_t>((x - rect.x()) +
                                        (y - rect.y()) * rect.width());
}

struct NoiseSource {
  // Returns the pixel at |x|, |y| in canvas coordinates.
  uint32_t At(int x, int y) const { return pixels[PixelIndex(rect, x, y)]; }

  // Where |pixels| are on the canvas. It has to include every neighbor of the
  // pixels being noised, as clamped to |canvas|.
  gfx::Rect rect;
  gfx::Rect canvas;
  // Quantized pixels of |rect|, see QuantizePixels().
  Vector<uint32_t> pixels;
};

using NeighborhoodColumn = std::array<uint32_t, 3>;
using Neighborhood = std::array<NeighborhoodColumn, 3>;

bool IsSmoothNeighborhood(const Neighborhood& neighborhood) {
  // The smoothness decision must use the source pixels, not already-noised
  // output.
  RgbBytes min_rgb = kMinRgbInitialValue;
  RgbBytes max_rgb = kMaxRgbInitialValue;
  for (const NeighborhoodColumn& column : neighborhood) {
    for (const uint32_t sample_pixel : column) {
      for (size_t channel = 0; channel < kRgbChannelsPerPixel; ++channel) {
        const uint8_t value =
            static_cast<uint8_t>((sample_pixel >> (channel * 8)) & 0xffu);
        min_rgb[channel] = std::min(min_rgb[channel], value);
        max_rgb[channel] = std::max(max_rgb[channel], value);
      }
    }
  }
  for (size_t channel = 0; channel < min_rgb.size(); ++channel) {
    if (max_rgb[channel] - min_rgb[channel] > kSmoothNeighborhoodRgbRange) {
      return false;
    }
  }
  return true;
}

void UpdateHashWithPixelCoordinates(HeliumNoiseHash& hash, int x, int y) {
  const uint64_t packed_coordinate =
      (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32) |
      static_cast<uint32_t>(x);
  // Adjacent packed coordinates can otherwise produce visible axis-aligned
  // patterns on flat fills, so avalanche them before updating the hash.
  hash.Update(MixCanvasCoordinateSeed(packed_coordinate));
}

// Computes noise for the pixels of |rect| on the canvas from |source|, using
// |token_hash| as the source for pseudo-randomness, and applies it to each
// with |noise_pixel_at|, which gets the pixel's index within |rect|.
//
// The stable content component keeps repeated copies from averaging back to raw
// pixels. A separate coordinate component keeps a copied calibration sample
// from subtracting that stable component perfectly.
template <typename NoisePixelAt>
void HeliumNoisePixels(const HeliumNoiseHash& token_hash,
                       const NoiseSource& source,
                       const gfx::Rect& rect,
                       NoisePixelAt noise_pixel_at) {
  const gfx::Rect noised_rect = gfx::IntersectRects(rect, source.canvas);
  for (int y = noised_rect.y(); y < noised_rect.bottom(); ++y) {
    const auto column_at = [&source, y](int x) {
      const int sample_x =
          std::clamp(x, source.canvas.x(), source.canvas.right() - 1);
      NeighborhoodColumn column;
      for (int dy = -1; dy <= 1; ++dy) {
        const int sample_y =
            std::clamp(y + dy, source.canvas.y(), source.canvas.bottom() - 1);
        column[dy + 1] = source.At(sample_x, sample_y);
      }

      return column;
    };

    Neighborhood neighborhood = {NeighborhoodColumn(),
                                 column_at(noised_rect.x() - 1),
                                 column_at(noised_rect.x())};
    std::optional<Neighborhood> hashed_neighborhood;
    HeliumNoiseHash neighborhood_hash = token_hash;
    bool smooth_neighborhood = false;
    for (int x = noised_rect.x(); x < noised_rect.right(); ++x) {
      neighborhood = {neighborhood[1], neighborhood[2], column_at(x + 1)};
      const uint32_t source_pixel = neighborhood[1][1];
      if (source_pixel == 0u) {
        int next_x = x + 1;
        while (next_x < noised_rect.right() && source.At(next_x, y) == 0u) {
          ++next_x;
        }

        if (next_x > x + 1 && next_x < noised_rect.right()) {
          neighborhood = {NeighborhoodColumn(), column_at(next_x - 1),
                          column_at(next_x)};
        }

        x = next_x - 1;
        continue;
      }

      if (neighborhood != hashed_neighborhood) {
        neighborhood_hash = token_hash;
        neighborhood_hash.Update(source_pixel);
        for (size_t row = 0; row < 3; ++row) {
          for (const NeighborhoodColumn& column : neighborhood) {
            neighborhood_hash.Update(column[row]);
          }
        }

        smooth_neighborhood = IsSmoothNeighborhood(neighborhood);
        hashed_neighborhood = neighborhood;
      }

      HeliumNoiseHash content_hash = neighborhood_hash;
      HeliumNoiseHash coordinate_hash = token_hash;
      UpdateHashWithPixelCoordinates(coordinate_hash, x, y);
      coordinate_hash.Update(source_pixel);
      RgbNoise rgb_noise =
          GetRgbNoiseVector(content_hash, coordinate_hash, smooth_neighborhood);
      noise_pixel_at(base::checked_cast<size_t>((x - rect.x()) +
                                                (y - rect.y()) * rect.width()),
                     coordinate_hash, rgb_noise);
    }
  }
}

// Noises |pixels| of |color_type| in place. They cover |rect| on the canvas,
// tightly packed with 4 channels per pixel.
void HeliumNoisePixelBuffer(const HeliumNoiseHash& token_hash,
                            const NoiseSource& source,
                            SkColorType color_type,
                            base::span<uint8_t> pixels,
                            const gfx::Rect& rect) {
  switch (color_type) {
    case kRGBA_8888_SkColorType:
    case kBGRA_8888_SkColorType:
      CHECK_EQ(pixels.size(),
               CheckedPixelStorageSize(rect.width(), rect.height(),
                                       sizeof(uint8_t)));
      HeliumNoisePixels(token_hash, source, rect,
                        [pixels](size_t index, HeliumNoiseHash& coordinate_hash,
                                 const RgbNoise& rgb_noise) {
                          HeliumNoisePixel(
                              GetPixel<kChannelsPerPixel>(pixels, index),
                              coordinate_hash, rgb_noise);
                        });
      return;
    case kRGBA_F16_SkColorType:
      CHECK_EQ(pixels.size(), CheckedPixelStorageSize(
                                  rect.width(), rect.height(), sizeof(SkHalf)));
      HeliumNoisePixels(token_hash, source, rect,
                        [pixels](size_t index, HeliumNoiseHash& coordinate_hash,
                                 const RgbNoise& rgb_noise) {
                          auto half_pixel =
                              GetPixel<kHalfFloatPixelBytes>(pixels, index);
                          std::array<float, kChannelsPerPixel> pixel =
                              LoadHalfFloatPixel(half_pixel);
                          HeliumNoiseFloatPixel(base::span(pixel),
                                                coordinate_hash, rgb_noise);
                          StoreHalfFloatPixel(half_pixel, pixel);
                        });
      return;
    case kRGBA_F32_SkColorType:
      CHECK_EQ(pixels.size(), CheckedPixelStorageSize(
                                  rect.width(), rect.height(), sizeof(float)));
      HeliumNoisePixels(token_hash, source, rect,
                        [pixels](size_t index, HeliumNoiseHash& coordinate_hash,
                                 const RgbNoise& rgb_noise) {
                          auto float_pixel =
                              GetPixel<kFloatPixelBytes>(pixels, index);
                          std::array<float, kChannelsPerPixel> pixel =
                              LoadFloatPixel(float_pixel);
                          HeliumNoiseFloatPixel(base::span(pixel),
                                                coordinate_hash, rgb_noise);
                          StoreFloatPixel(float_pixel, pixel);
                        });
      return;
    default:
      NOTREACHED() << "Unsupported canvas color type for noising: "
                   << static_cast<int>(color_type);
  }
}

std::optional<HeliumNoiseHash> GetCanvasTokenHash(
    ExecutionContext* execution_context) {
  if (!base::FeatureList::IsEnabled(blink::features::kHeliumNoiseCanvas)) {
    return std::nullopt;
  }

  if (!execution_context || !execution_context->GetHeliumNoiseTokens().contains(
                                HeliumNoiseFeature::kCanvas)) {
    return std::nullopt;
  }

  return HeliumNoiseHash(execution_context->GetHeliumNoiseTokens().at(
      HeliumNoiseFeature::kCanvas));
}

bool IsSupportedNoisingColorType(SkColorType color_type) {
  switch (color_type) {
    case kRGBA_8888_SkColorType:
    case kBGRA_8888_SkColorType:
    case kRGBA_F16_SkColorType:
    case kRGBA_F32_SkColorType:
      return true;
    default:
      return false;
  }
}

}  // namespace

// static
bool CanvasNoisingHelper::MaybeNoiseSnapshot(
    ExecutionContext* execution_context,
    scoped_refptr<StaticBitmapImage>& snapshot) {
  CHECK(snapshot);

  std::optional<HeliumNoiseHash> token_hash =
      GetCanvasTokenHash(execution_context);
  if (!token_hash) {
    return false;
  }

  // Read back unpremultiplied pixels because noising mutates raw channel
  // values, including alpha for non-transparent/non-opaque pixels. If the
  // snapshot format does not map to a noising-supported color type, read it
  // back as RGBA_8888 and noise that representation. RGBA_8888 is the default
  // ImageData format (see |color_type| in t/b/r/c/html/canvas/image_data.cc).
  SkColorType color_type =
      viz::ToClosestSkColorType(snapshot->GetSharedImageFormat());
  if (!IsSupportedNoisingColorType(color_type)) {
    color_type = kRGBA_8888_SkColorType;
  }
  auto info = SkImageInfo::Make(
      snapshot->GetSize().width(), snapshot->GetSize().height(), color_type,
      kUnpremul_SkAlphaType, snapshot->GetColorSpace().ToSkColorSpace());
  SkBitmap bm;
  if (!bm.tryAllocPixels(info)) {
    return false;
  }

  // Copy the original pixels from snapshot to the modifiable SkPixmap. SkBitmap
  // should already allocate the correct amount of pixels, so this shouldn't
  // fail because of memory allocation.
  auto pixmap_to_noise = bm.pixmap();
  PaintImage paint_image = snapshot->PaintImageForCurrentFrame();
  if (!paint_image.readPixels(bm.info(), pixmap_to_noise.writable_addr(),
                              bm.rowBytes(), 0, 0)) {
    return false;
  }

  base::span<uint8_t> modify_pixels =
      gfx::SkPixmapToWritableSpan(pixmap_to_noise);
  const gfx::Rect canvas_rect(pixmap_to_noise.width(),
                              pixmap_to_noise.height());
  const NoiseSource source{
      canvas_rect, canvas_rect,
      QuantizePixels(pixmap_to_noise.colorType(), modify_pixels)};
  HeliumNoisePixelBuffer(*token_hash, source, pixmap_to_noise.colorType(),
                         modify_pixels, canvas_rect);

  auto noised_image = bm.asImage();
  snapshot = blink::UnacceleratedStaticBitmapImage::Create(
      std::move(noised_image), snapshot->Orientation());

  return true;
}

// static
bool CanvasNoisingHelper::MaybeNoiseImageData(
    ExecutionContext* execution_context,
    StaticBitmapImage& snapshot,
    ImageData* image_data,
    int source_x,
    int source_y) {
  CHECK(image_data);

  std::optional<HeliumNoiseHash> token_hash =
      GetCanvasTokenHash(execution_context);
  if (!token_hash) {
    return false;
  }

  base::span<uint8_t> pixels = image_data->RawByteSpan();
  SkColorType color_type = image_data->GetSkColorType();
  if (!IsSupportedNoisingColorType(color_type)) {
    // ImageData creation currently only exposes RGBA_8888, RGBA_F16, and
    // RGBA_F32. If a future ImageData format reaches this path before noising
    // support is added, avoid both renderer crashes and unnoised readback.
    DCHECK(false) << "Trying to noise unsupported color type: " << color_type;
    std::ranges::fill(pixels, 0u);
    return true;
  }

  const gfx::Rect canvas_rect(snapshot.GetSize());
  const gfx::Rect image_data_rect(source_x, source_y, image_data->width(),
                                  image_data->height());
  gfx::Rect source_rect = gfx::IntersectRects(image_data_rect, canvas_rect);
  if (source_rect.IsEmpty()) {
    return false;
  }
  // The readback's edge pixels have neighbors on the canvas outside of it.
  source_rect.Outset(1);
  source_rect.Intersect(canvas_rect);

  NoiseSource source{source_rect, canvas_rect, {}};
  SkPixmap image_data_pixmap = image_data->GetSkPixmap();
  SkBitmap bm;
  if (image_data_rect.Contains(source_rect)) {
    // The readback already has every pixel its noise depends on.
    source.rect = image_data_rect;
    source.pixels = QuantizePixels(color_type, pixels);
  } else if (bm.tryAllocPixels(image_data_pixmap.info().makeWH(
                 source_rect.width(), source_rect.height())) &&
             snapshot.PaintImageForCurrentFrame().readPixels(
                 bm.info(), bm.getPixels(), bm.rowBytes(), source_rect.x(),
                 source_rect.y())) {
    source.pixels =
        QuantizePixels(color_type, gfx::SkPixmapToSpan(bm.pixmap()));
    // GPU readbacks can fail without reporting it, so only take the pixels
    // around the readback from this read. The readback's own pixels decide
    // what gets noised, and a failed read can't make them look empty.
    const Vector<uint32_t> readback = QuantizePixels(color_type, pixels);
    const gfx::Rect readback_rect =
        gfx::IntersectRects(image_data_rect, canvas_rect);
    for (int y = readback_rect.y(); y < readback_rect.bottom(); ++y) {
      const size_t row_width =
          base::checked_cast<size_t>(readback_rect.width());
      base::span(source.pixels)
          .subspan(PixelIndex(source_rect, readback_rect.x(), y), row_width)
          .copy_from(base::span(readback).subspan(
              PixelIndex(image_data_rect, readback_rect.x(), y), row_width));
    }
  } else {
    // Without the pixels around it, the readback can only be noised as if it
    // were the whole canvas, so its edges get different noise than in a full
    // readback.
    source = {image_data_rect, image_data_rect,
              QuantizePixels(color_type, pixels)};
  }

  HeliumNoisePixelBuffer(*token_hash, source, color_type, pixels,
                         image_data_rect);
  return true;
}

}  // namespace blink

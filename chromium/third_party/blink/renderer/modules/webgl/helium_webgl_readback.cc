// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/modules/webgl/helium_webgl_readback.h"

#include <optional>

#include "base/numerics/checked_math.h"
#include "gpu/command_buffer/client/gles2_interface.h"
#include "third_party/angle/include/GLES2/gl2ext.h"
#include "third_party/angle/include/GLES3/gl3.h"
#include "third_party/blink/renderer/core/helium_noise/canvas_noising_helper.h"
#include "third_party/blink/renderer/platform/wtf/vector.h"

namespace blink {

namespace {

using ReadbackFormat = CanvasNoisingHelper::ReadbackFormat;

std::optional<ReadbackFormat> FormatOf(GLenum format, GLenum type) {
  unsigned components = 0;
  unsigned component_bytes = 0;
  if (!WebGLImageConversion::ComputeFormatAndTypeParameters(
          format, type, &components, &component_bytes)) {
    return std::nullopt;
  }

  ReadbackFormat layout;
  layout.pixel_bytes = components * component_bytes;
  layout.component_bytes = component_bytes;
  layout.noised_components = components == 4 ? 3 : components;
  switch (type) {
    case GL_UNSIGNED_BYTE:
    case GL_BYTE:
      layout.mask = 0xFF;
      break;
    case GL_UNSIGNED_SHORT:
    case GL_SHORT:
      layout.mask = 0xFFFF;
      break;
    case GL_UNSIGNED_INT:
    case GL_INT:
      layout.mask = 0xFFFFFFFF;
      break;
    case GL_FLOAT:
      layout.mask = 0x007FFFFF;
      layout.exponent_mask = 0x7F800000;
      break;
    case GL_HALF_FLOAT:
    case GL_HALF_FLOAT_OES:
      layout.mask = 0x03FF;
      layout.exponent_mask = 0x7C00;
      break;
    // Packed types are one component: the noise goes to the lowest bits of
    // their least significant colour.
    case GL_UNSIGNED_SHORT_5_6_5:
      layout.mask = 0x001F;
      break;
    case GL_UNSIGNED_SHORT_4_4_4_4:
      layout.mask = 0x00F0;
      break;
    case GL_UNSIGNED_SHORT_5_5_5_1:
      layout.mask = 0x003E;
      break;
    case GL_UNSIGNED_INT_2_10_10_10_REV:
      layout.mask = 0x000003FF;
      break;
    case GL_UNSIGNED_INT_10F_11F_11F_REV:
      layout.mask = 0x0000003F;
      break;
    case GL_UNSIGNED_INT_5_9_9_9_REV:
      layout.mask = 0x000001FF;
      break;
    default:
      return std::nullopt;
  }
  return layout;
}

}  // namespace

void HeliumNoiseReadPixels(gpu::gles2::GLES2Interface* gl,
                           bool is_webgl2,
                           const WebGLImageConversion::PixelStoreParams& params,
                           GLint x,
                           GLint y,
                           GLsizei width,
                           GLsizei height,
                           GLenum format,
                           GLenum type,
                           base::span<uint8_t> data,
                           uint64_t seed) {
  const std::optional<ReadbackFormat> layout = FormatOf(format, type);
  unsigned size = 0;
  unsigned padding = 0;
  unsigned skip = 0;
  base::CheckedNumeric<wtf_size_t> surroundings_size = base::CheckAdd(width, 2);
  surroundings_size *= base::CheckAdd(height, 2);
  surroundings_size *= layout ? layout->pixel_bytes : 0;
  if (!seed || !layout || width <= 0 || height <= 0 ||
      !base::CheckSub(x, 1).IsValid() || !base::CheckSub(y, 1).IsValid() ||
      !surroundings_size.IsValid() ||
      WebGLImageConversion::ComputeImageSizeInBytes(format, type, width, height,
                                                    1, params, &size, &padding,
                                                    &skip) != GL_NO_ERROR) {
    return;
  }

  // Read the pixels again with a border, packed tightly.
  Vector<uint8_t> surroundings(surroundings_size.ValueOrDie());
  gl->PixelStorei(GL_PACK_ALIGNMENT, 1);
  if (is_webgl2) {
    gl->PixelStorei(GL_PACK_ROW_LENGTH, 0);
    gl->PixelStorei(GL_PACK_SKIP_PIXELS, 0);
    gl->PixelStorei(GL_PACK_SKIP_ROWS, 0);
  }
  gl->ReadPixels(x - 1, y - 1, width + 2, height + 2, format, type,
                 surroundings.data());
  gl->PixelStorei(GL_PACK_ALIGNMENT, params.alignment);
  if (is_webgl2) {
    gl->PixelStorei(GL_PACK_ROW_LENGTH, params.row_length);
    gl->PixelStorei(GL_PACK_SKIP_PIXELS, params.skip_pixels);
    gl->PixelStorei(GL_PACK_SKIP_ROWS, params.skip_rows);
  }

  const size_t row_pixels = params.row_length > 0 ? params.row_length : width;
  CanvasNoisingHelper::NoiseReadback(surroundings, data.subspan(skip),
                                     row_pixels * layout->pixel_bytes + padding,
                                     width, height, seed, *layout);
}

bool HeliumReadPixelsToPackBuffer(
    gpu::gles2::GLES2Interface* gl,
    const WebGLImageConversion::PixelStoreParams& params,
    GLint x,
    GLint y,
    GLsizei width,
    GLsizei height,
    GLenum format,
    GLenum type,
    GLintptr offset,
    GLuint buffer,
    uint64_t seed) {
  const std::optional<ReadbackFormat> layout = FormatOf(format, type);
  unsigned size = 0;
  unsigned padding = 0;
  unsigned skip = 0;
  if (!seed || !layout || width <= 0 || height <= 0 ||
      WebGLImageConversion::ComputeImageSizeInBytes(format, type, width, height,
                                                    1, params, &size, &padding,
                                                    &skip) != GL_NO_ERROR ||
      !base::CheckAdd(size, skip).IsValid<wtf_size_t>()) {
    return false;
  }

  Vector<uint8_t> pixels(size + skip);
  gl->BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  gl->ReadPixels(x, y, width, height, format, type, pixels.data());
  HeliumNoiseReadPixels(gl, /*is_webgl2=*/true, params, x, y, width, height,
                        format, type, pixels, seed);
  gl->BindBuffer(GL_PIXEL_PACK_BUFFER, buffer);

  // Only the pixels are written, as a read into the buffer does.
  const size_t row_pixels = params.row_length > 0 ? params.row_length : width;
  const size_t row_bytes = row_pixels * layout->pixel_bytes + padding;
  const size_t pixel_row_bytes = width * layout->pixel_bytes;
  for (size_t row = 0; row < static_cast<size_t>(height); ++row) {
    const size_t at = skip + row * row_bytes;
    gl->BufferSubData(GL_PIXEL_PACK_BUFFER, offset + at, pixel_row_bytes,
                      base::span(pixels).subspan(at, pixel_row_bytes).data());
  }
  return true;
}

}  // namespace blink

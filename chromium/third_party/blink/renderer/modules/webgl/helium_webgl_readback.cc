// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/modules/webgl/helium_webgl_readback.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/compiler_specific.h"
#include "base/containers/heap_array.h"
#include "base/numerics/checked_math.h"
#include "base/numerics/safe_conversions.h"
#include "gpu/command_buffer/client/gles2_interface.h"
#include "third_party/angle/include/GLES2/gl2ext.h"
#include "third_party/angle/include/GLES3/gl3.h"
#include "third_party/blink/renderer/core/helium_noise/canvas_noising_helper.h"
#include "third_party/blink/renderer/modules/webgl/webgl_buffer.h"
#include "third_party/blink/renderer/modules/webgl/webgl_transform_feedback.h"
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

// The 32-bit words that a transform feedback varying of |type| writes, and
// whether they are floats.
struct Varying {
  wtf_size_t words = 0;
  bool is_float = false;
};

Varying VaryingOf(GLenum type) {
  switch (type) {
    case GL_FLOAT:
      return {1, true};
    case GL_FLOAT_VEC2:
      return {2, true};
    case GL_FLOAT_VEC3:
      return {3, true};
    case GL_FLOAT_VEC4:
    case GL_FLOAT_MAT2:
      return {4, true};
    case GL_FLOAT_MAT2x3:
    case GL_FLOAT_MAT3x2:
      return {6, true};
    case GL_FLOAT_MAT2x4:
    case GL_FLOAT_MAT4x2:
      return {8, true};
    case GL_FLOAT_MAT3:
      return {9, true};
    case GL_FLOAT_MAT3x4:
    case GL_FLOAT_MAT4x3:
      return {12, true};
    case GL_FLOAT_MAT4:
      return {16, true};
    case GL_INT:
    case GL_UNSIGNED_INT:
      return {1, false};
    case GL_INT_VEC2:
    case GL_UNSIGNED_INT_VEC2:
      return {2, false};
    case GL_INT_VEC3:
    case GL_UNSIGNED_INT_VEC3:
      return {3, false};
    case GL_INT_VEC4:
    case GL_UNSIGNED_INT_VEC4:
      return {4, false};
    default:
      return {};
  }
}

// |value| modulo |divisor|, never negative.
int64_t Modulo(int64_t value, int64_t divisor) {
  const int64_t remainder = value % divisor;
  return remainder < 0 ? remainder + divisor : remainder;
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

void HeliumMarkFeedbackBuffers(gpu::gles2::GLES2Interface* gl,
                               GLuint program,
                               const WebGLTransformFeedback& feedback,
                               uint64_t seed) {
  if (!seed) {
    return;
  }

  GLint varyings = 0;
  GLint mode = 0;
  GLint name_length = 0;
  gl->GetProgramiv(program, GL_TRANSFORM_FEEDBACK_VARYINGS, &varyings);
  gl->GetProgramiv(program, GL_TRANSFORM_FEEDBACK_BUFFER_MODE, &mode);
  gl->GetProgramiv(program, GL_TRANSFORM_FEEDBACK_VARYING_MAX_LENGTH,
                   &name_length);
  if (varyings <= 0 || name_length <= 0) {
    return;
  }

  const bool separate = mode == GL_SEPARATE_ATTRIBS;
  Vector<Vector<bool>> layouts(separate ? varyings : 1);
  auto name = base::HeapArray<GLchar>::WithSize(name_length);
  for (GLint index = 0; index < varyings; ++index) {
    GLsizei length = 0;
    GLsizei size = 0;
    GLenum type = 0;
    gl->GetTransformFeedbackVarying(program, index, name_length, &length, &size,
                                    &type, name.data());
    const Varying varying = VaryingOf(type);
    layouts[separate ? index : 0].Grow(
        layouts[separate ? index : 0].size() + varying.words * size);
    std::ranges::fill(
        base::span(layouts[separate ? index : 0]).last(varying.words * size),
        varying.is_float);
  }

  for (wtf_size_t index = 0; index < layouts.size(); ++index) {
    WebGLBuffer* buffer = nullptr;
    if (!feedback.GetBoundIndexedTransformFeedbackBuffer(index, &buffer) ||
        !buffer) {
      continue;
    }
    if (!layouts[index].Contains(true)) {
      buffer->HeliumFeedback() = {};
      continue;
    }
    GLint64 start = 0;
    if (layouts[index].Contains(false)) {
      gl->GetInteger64i_v(GL_TRANSFORM_FEEDBACK_BUFFER_START, index, &start);
    }
    buffer->HeliumFeedback() = {std::move(layouts[index]), start};
  }
}

void HeliumCopyFeedbackLayout(WebGLBuffer& from,
                              WebGLBuffer& to,
                              int64_t shift) {
  const HeliumFeedbackLayout& layout = from.HeliumFeedback();
  if (!layout.floats.empty()) {
    to.HeliumFeedback() = {layout.floats, layout.start + shift};
  }
}

bool HeliumReadFeedbackBuffer(gpu::gles2::GLES2Interface* gl,
                              GLenum target,
                              WebGLBuffer& buffer,
                              int64_t offset,
                              void* data,
                              int64_t size,
                              uint64_t seed) {
  const HeliumFeedbackLayout& layout = buffer.HeliumFeedback();
  if (!seed || layout.floats.empty()) {
    return false;
  }

  // Whole words are read, so that the noise on a word does not depend on
  // which of its bytes are asked for.
  const int64_t end = offset + size;
  const int64_t begin =
      std::max<int64_t>(offset - Modulo(offset - layout.start, 4), 0);
  const int64_t limit =
      std::min(end + Modulo(layout.start - end, 4), buffer.GetSize());
  Vector<uint8_t> bytes(base::checked_cast<wtf_size_t>(limit - begin));
  gl->GetBufferSubDataCHROMIUM(target, begin, bytes.size(), bytes.data());

  const int64_t words = base::checked_cast<int64_t>(layout.floats.size());
  for (int64_t at = begin + Modulo(layout.start - begin, 4); at + 4 <= limit;
       at += 4) {
    if (layout.floats[base::checked_cast<wtf_size_t>(
            Modulo((at - layout.start) / 4, words))]) {
      CanvasNoisingHelper::NoiseFloat(
          base::span(bytes)
              .subspan(base::checked_cast<size_t>(at - begin))
              .first<4>(),
          seed);
    }
  }
  // SAFETY: the caller validated that |data| holds |size| bytes.
  UNSAFE_BUFFERS(
      base::span(static_cast<uint8_t*>(data), base::checked_cast<size_t>(size)))
      .copy_from(base::span(bytes).subspan(
          base::checked_cast<size_t>(offset - begin),
          base::checked_cast<size_t>(size)));
  return true;
}

}  // namespace blink

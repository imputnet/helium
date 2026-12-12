// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_HELIUM_WEBGL_READBACK_H_
#define THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_HELIUM_WEBGL_READBACK_H_

#include <stdint.h>

#include "base/containers/span.h"
#include "third_party/angle/include/GLES2/gl2.h"
#include "third_party/blink/renderer/platform/graphics/gpu/webgl_image_conversion.h"
#include "third_party/blink/renderer/platform/wtf/vector.h"

namespace gpu::gles2 {
class GLES2Interface;
}

namespace blink {

class WebGLBuffer;
class WebGLTransformFeedback;

// What transform feedback wrote into a buffer: whether each 32-bit word of a
// vertex is a float, and the byte the first vertex starts at. Empty for a
// buffer that holds no such floats.
struct HeliumFeedbackLayout {
  Vector<bool> floats;
  int64_t start = 0;
};

// Noises what glReadPixels() has just written to |data|, laid out as |params|
// ask, by reading the same pixels once more with a border. Does nothing
// without a |seed|, and for a format and type it does not know.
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
                           uint64_t seed);

// Does what glReadPixels() into pixel pack |buffer| at |offset| does, with
// noise: the pixels go through memory. Returns false, having read nothing,
// where they get no noise.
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
    uint64_t seed);


// Records what transform feedback with |program| is about to write into the
// buffers bound to |feedback|. Does nothing without a |seed|.
void HeliumMarkFeedbackBuffers(gpu::gles2::GLES2Interface* gl,
                               GLuint program,
                               const WebGLTransformFeedback& feedback,
                               uint64_t seed);

// Carries the layout of |from| over to |to| after a copy that moved bytes by
// |shift|.
void HeliumCopyFeedbackLayout(WebGLBuffer& from, WebGLBuffer& to, int64_t shift);

// Reads |size| bytes of |buffer|, bound to |target|, from |offset| on into
// |data|, with noise on the floats that transform feedback wrote. Returns
// false, having read nothing, if the buffer holds none or there is no |seed|.
bool HeliumReadFeedbackBuffer(gpu::gles2::GLES2Interface* gl,
                              GLenum target,
                              WebGLBuffer& buffer,
                              int64_t offset,
                              void* data,
                              int64_t size,
                              uint64_t seed);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_HELIUM_WEBGL_READBACK_H_

// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/webgl_limits.h"

#include <algorithm>
#include <limits>

#include "third_party/blink/renderer/core/helium_noise/noise_level.h"

namespace blink {

namespace {

struct Limit {
  unsigned pname;
  double value;
  // Set where a larger value is the weaker one.
  bool at_least = false;
};

// The weakest values seen across Direct3D 11, Metal, OpenGL and Vulkan on
// desktop GPUs and with Mesa, by their GL names.
constexpr Limit kLimits[] = {
    {0x0D33, 16384},  // MAX_TEXTURE_SIZE
    {0x851C, 16384},  // MAX_CUBE_MAP_TEXTURE_SIZE
    {0x84E8, 16384},  // MAX_RENDERBUFFER_SIZE
    {0x0D3A, 16384},  // MAX_VIEWPORT_DIMS
    {0x8DFB, 1024},   // MAX_VERTEX_UNIFORM_VECTORS
    {0x8DFD, 1024},   // MAX_FRAGMENT_UNIFORM_VECTORS
    {0x8DFC, 30},     // MAX_VARYING_VECTORS
    {0x8B4D, 32},     // MAX_COMBINED_TEXTURE_IMAGE_UNITS
    {0x8B4C, 16},     // MAX_VERTEX_TEXTURE_IMAGE_UNITS
    {0x8872, 16},     // MAX_TEXTURE_IMAGE_UNITS
    {0x846E, 1},      // ALIASED_LINE_WIDTH_RANGE
    {0x846D, 255},    // ALIASED_POINT_SIZE_RANGE
    {0x0D50, 4},      // SUBPIXEL_BITS
    {0x8073, 2048},   // MAX_3D_TEXTURE_SIZE
    {0x88FF, 2048},   // MAX_ARRAY_TEXTURE_LAYERS
    {0x8D57, 4},      // MAX_SAMPLES
    {0x8A2F, 24},     // MAX_UNIFORM_BUFFER_BINDINGS
    {0x8A30, 16384},  // MAX_UNIFORM_BLOCK_SIZE
    {0x8B4A, 4096},   // MAX_VERTEX_UNIFORM_COMPONENTS
    {0x8B49, 4096},   // MAX_FRAGMENT_UNIFORM_COMPONENTS
    // What the block and component limits here add up to.
    {0x8A31, 53248},       // MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS
    {0x8A33, 53248},       // MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS
    {0x8B4B, 120},         // MAX_VARYING_COMPONENTS
    {0x9122, 120},         // MAX_VERTEX_OUTPUT_COMPONENTS
    {0x9125, 120},         // MAX_FRAGMENT_INPUT_COMPONENTS
    {0x8A2E, 24},          // MAX_COMBINED_UNIFORM_BLOCKS
    {0x8A2B, 12},          // MAX_VERTEX_UNIFORM_BLOCKS
    {0x8A2D, 12},          // MAX_FRAGMENT_UNIFORM_BLOCKS
    {0x8C8A, 64},          // MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS
    {0x8C80, 4},           // MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS
    {0x8D6B, 1073741823},  // MAX_ELEMENT_INDEX
    {0x80E9, 3000},        // MAX_ELEMENTS_INDICES
    {0x80E8, 3000},        // MAX_ELEMENTS_VERTICES
    {0x84FD, 2},           // MAX_TEXTURE_LOD_BIAS
    {0x8A34, 256, true},   // UNIFORM_BUFFER_OFFSET_ALIGNMENT
    {0x8905, 7},           // MAX_PROGRAM_TEXEL_OFFSET
    {0x8904, -8, true},    // MIN_PROGRAM_TEXEL_OFFSET
};

constexpr unsigned kLowFloat = 0x8DF0;
constexpr unsigned kMediumFloat = 0x8DF1;
constexpr unsigned kLowInt = 0x8DF3;
constexpr unsigned kMediumInt = 0x8DF4;

// The extensions that all of those setups have, sorted.
constexpr std::string_view kExtensions[] = {
    "ANGLE_instanced_arrays",
    "EXT_blend_minmax",
    "EXT_clip_control",
    "EXT_color_buffer_float",
    "EXT_color_buffer_half_float",
    "EXT_conservative_depth",
    "EXT_depth_clamp",
    "EXT_disjoint_timer_query",
    "EXT_disjoint_timer_query_webgl2",
    "EXT_float_blend",
    "EXT_frag_depth",
    "EXT_polygon_offset_clamp",
    "EXT_render_snorm",
    "EXT_sRGB",
    "EXT_shader_texture_lod",
    "EXT_texture_compression_bptc",
    "EXT_texture_compression_rgtc",
    "EXT_texture_filter_anisotropic",
    "EXT_texture_mirror_clamp_to_edge",
    "EXT_texture_norm16",
    "NV_shader_noperspective_interpolation",
    "OES_element_index_uint",
    "OES_fbo_render_mipmap",
    "OES_sample_variables",
    "OES_shader_multisample_interpolation",
    "OES_standard_derivatives",
    "OES_texture_float",
    "OES_texture_float_linear",
    "OES_texture_half_float",
    "OES_texture_half_float_linear",
    "OES_vertex_array_object",
    "WEBGL_blend_func_extended",
    "WEBGL_color_buffer_float",
    "WEBGL_compressed_texture_s3tc",
    "WEBGL_compressed_texture_s3tc_srgb",
    "WEBGL_debug_renderer_info",
    "WEBGL_debug_shaders",
    "WEBGL_depth_texture",
    "WEBGL_lose_context",
    "WEBGL_multi_draw",
    "WEBGL_polygon_mode",
    "WEBGL_shader_pixel_local_storage",
    "WEBGL_stencil_texturing",
};

}  // namespace

double HeliumWebGLLimitValue(const ExecutionContext* context,
                             unsigned pname,
                             double value) {
  if (!HeliumNoiseStrict(context)) {
    return value;
  }
  for (const Limit& limit : kLimits) {
    if (limit.pname == pname) {
      return limit.at_least ? std::max(value, limit.value)
                            : std::min(value, limit.value);
    }
  }
  return value;
}

base::span<const int> HeliumLimitWebGLSamples(const ExecutionContext* context,
                                              base::span<int> counts) {
  constexpr unsigned kMaxSamples = 0x8D57;
  const int limit = HeliumWebGLLimit(context, kMaxSamples,
                                     std::numeric_limits<int>::max());
  const auto beyond = std::ranges::remove_if(
      counts, [limit](int count) { return count > limit; });
  return counts.first(
      static_cast<size_t>(std::ranges::distance(counts.begin(), beyond.begin())));
}

bool HeliumAllowsWebGLExtension(const ExecutionContext* context,
                                std::string_view name) {
  return !HeliumNoiseStrict(context) ||
         std::ranges::binary_search(kExtensions, name);
}

void HeliumLimitWebGLPrecision(const ExecutionContext* context,
                               unsigned precision_type,
                               base::span<int, 2> range,
                               int& precision) {
  if (!HeliumNoiseStrict(context)) {
    return;
  }
  if (precision_type == kLowFloat || precision_type == kMediumFloat) {
    range[0] = std::min(range[0], 15);
    range[1] = std::min(range[1], 15);
    precision = std::min(precision, 10);
  } else if (precision_type == kLowInt || precision_type == kMediumInt) {
    range[0] = std::min(range[0], 15);
    range[1] = std::min(range[1], 14);
  }
}

}  // namespace blink

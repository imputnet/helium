// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_WEBGL_LIMITS_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_WEBGL_LIMITS_H_

#include <string_view>

#include "base/containers/span.h"
#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class ExecutionContext;

// At the strict level a WebGL context claims no more than the weakest common
// desktop setup, so that its limits and extensions say nothing about the GPU.

// Returns what getParameter() reports for |pname| in place of |value|.
CORE_EXPORT double HeliumWebGLLimitValue(const ExecutionContext* context,
                                         unsigned pname,
                                         double value);

template <typename T>
T HeliumWebGLLimit(const ExecutionContext* context, unsigned pname, T value) {
  return static_cast<T>(
      HeliumWebGLLimitValue(context, pname, static_cast<double>(value)));
}

// Returns the sample |counts| that getInternalformatParameter() reports,
// moved to the front.
CORE_EXPORT base::span<const int> HeliumLimitWebGLSamples(
    const ExecutionContext* context,
    base::span<int> counts);

CORE_EXPORT bool HeliumAllowsWebGLExtension(const ExecutionContext* context,
                                            std::string_view name);

// Adjusts what getShaderPrecisionFormat() reports for |precision_type|.
CORE_EXPORT void HeliumLimitWebGLPrecision(const ExecutionContext* context,
                                           unsigned precision_type,
                                           base::span<int, 2> range,
                                           int& precision);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_WEBGL_LIMITS_H_

// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_GPU_MODEL_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_GPU_MODEL_H_

#include <vector>

#include "third_party/blink/renderer/core/core_export.h"
#include "third_party/blink/renderer/platform/wtf/text/wtf_string.h"

namespace blink {

class ExecutionContext;

// Returns the WebGL renderer string `renderer` with its GPU model swapped for
// the most common model of the same vendor and architecture.
CORE_EXPORT String HeliumGeneralizeGpuModel(ExecutionContext* context,
                                            const String& renderer);

// Returns the core counts a machine with `core_count` logical cores can report
// that machines with the generalized GPU model come with. Returns none if the
// model does not limit them.
std::vector<unsigned> HeliumGpuModelCoreCounts(ExecutionContext* context,
                                               unsigned core_count);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_GPU_MODEL_H_

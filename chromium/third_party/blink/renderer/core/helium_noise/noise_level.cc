// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/noise_level.h"

#include "third_party/blink/renderer/core/execution_context/execution_context.h"

namespace blink {

bool HeliumNoiseStrict(const ExecutionContext* context) {
  return context &&
         context->GetHeliumNoiseTokens().contains(HeliumNoiseFeature::kStrict);
}

}  // namespace blink

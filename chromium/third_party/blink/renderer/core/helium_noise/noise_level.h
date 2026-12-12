// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_NOISE_LEVEL_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_NOISE_LEVEL_H_

#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class ExecutionContext;

// At the strict level Helium Noise no longer tries to look like a common
// machine: it hides what the standard level only makes less precise.
CORE_EXPORT bool HeliumNoiseStrict(const ExecutionContext* context);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_NOISE_LEVEL_H_

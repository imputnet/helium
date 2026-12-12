// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_GPU_ID_H_
#define THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_GPU_ID_H_

#include <stdint.h>

#include "third_party/blink/public/common/common_export.h"

namespace blink {

// The PCI ids of the GPU that a process uses. Both are zero while the process
// does not know its GPU.
struct HeliumGpuId {
  uint32_t vendor_id = 0;
  uint32_t device_id = 0;
};

BLINK_COMMON_EXPORT void SetHeliumGpuId(HeliumGpuId id);
BLINK_COMMON_EXPORT HeliumGpuId GetHeliumGpuId();

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_GPU_ID_H_

// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/public/common/helium_noise/gpu_id.h"

#include <atomic>

namespace blink {

namespace {

std::atomic<uint64_t> g_gpu_id = 0;

}  // namespace

void SetHeliumGpuId(HeliumGpuId id) {
  g_gpu_id = uint64_t{id.vendor_id} << 32 | id.device_id;
}

HeliumGpuId GetHeliumGpuId() {
  const uint64_t id = g_gpu_id;
  return {static_cast<uint32_t>(id >> 32), static_cast<uint32_t>(id)};
}

}  // namespace blink

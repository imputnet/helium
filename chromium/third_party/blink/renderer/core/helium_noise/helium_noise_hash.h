// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_HELIUM_NOISE_HASH_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_HELIUM_NOISE_HASH_H_

#include <cstdint>

#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class HeliumNoiseToken;

// Uses the FNV1a hash function as a pseudo-random number generator. The caller
// should make sure that |Update| is called before the 64 bits of the current
// token hash have been consumed by |GetValueBelow|.
class CORE_EXPORT HeliumNoiseHash {
 public:
  explicit HeliumNoiseHash(HeliumNoiseToken token);

  // Computes a new pseudo-random value by hashing with the provided value.
  void Update(const uint64_t value);

  // Returns a (pseudo-)random value that is less than the provided |max_value|.
  // This consumes log2(max_value) bits of the current token hash. NEVER call
  // this function when insufficient bits of the hash are remaining. To reset
  // the available bits, use Update().
  int GetValueBelow(const int max_value);

 private:
  uint64_t token_hash_ = 0;
  int remaining_bits_ = 0;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_HELIUM_NOISE_HASH_H_

// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/helium_noise_hash.h"

#include <bit>
#include <cstdint>

#include "base/check.h"
#include "base/numerics/safe_conversions.h"
#include "third_party/blink/public/common/helium_noise/noise_token.h"

namespace blink {

namespace {
// FNV constants
// https://datatracker.ietf.org/doc/html/draft-eastlake-fnv#name-fnv-constants
constexpr uint64_t kFnvPrime = 0x00000100000001b3;
}  // namespace

HeliumNoiseHash::HeliumNoiseHash(HeliumNoiseToken token)
    : token_hash_(token.Value()) {}

void HeliumNoiseHash::Update(const uint64_t value) {
  token_hash_ ^= value;
  token_hash_ *= kFnvPrime;
  remaining_bits_ = 64;
}

int HeliumNoiseHash::GetValueBelow(const int max_value) {
  if (max_value <= 0) {
    return 0;
  }
  int required_bits = std::bit_width(base::checked_cast<uint64_t>(max_value));
  CHECK(remaining_bits_ >= required_bits);

  int value = (token_hash_ >> (64 - remaining_bits_)) % max_value;
  remaining_bits_ -= required_bits;
  return value;
}

}  // namespace blink

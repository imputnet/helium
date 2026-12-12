// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_H_
#define THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_H_

#include <compare>
#include <cstdint>

#include "base/containers/flat_map.h"
#include "mojo/public/cpp/bindings/default_construct_tag.h"
#include "third_party/blink/public/common/common_export.h"

namespace blink {

// Unique tokens per fingerprintable feature to prevent
// possible correlation.
enum class HeliumNoiseFeature {
  kCanvas,
  kAudio,
  kHardware,
  // Only handed out at the strict level.
  kStrict,
};

enum class HeliumNoiseLevel {
  kOff,
  // Keeps the browser looking like a common machine.
  kStandard,
  // Hides what it can, which sites can notice.
  kStrict,
};

// A wrapper class for a uint64_t noise token.
class BLINK_COMMON_EXPORT HeliumNoiseToken final {
 public:
  HeliumNoiseToken() = default;
  explicit HeliumNoiseToken(uint64_t token) : token_(token) {}

  // This constructor is only used by Mojo for typemap conversions.
  explicit HeliumNoiseToken(mojo::DefaultConstruct::Tag) {}

  uint64_t Value() const { return token_; }

  auto operator<=>(const HeliumNoiseToken& other) const = default;

 private:
  // Non-const because Mojo uses a constructor that doesn't initialize it for
  // type map conversions.
  uint64_t token_;
};

using HeliumNoiseTokenMap =
    base::flat_map<HeliumNoiseFeature, HeliumNoiseToken>;

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_H_

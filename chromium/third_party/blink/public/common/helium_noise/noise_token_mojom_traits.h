// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_MOJOM_TRAITS_H_
#define THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_MOJOM_TRAITS_H_

#include <cstdint>

#include "base/notreached.h"
#include "mojo/public/cpp/bindings/enum_traits.h"
#include "mojo/public/cpp/bindings/struct_traits.h"
#include "third_party/blink/public/common/common_export.h"
#include "third_party/blink/public/common/helium_noise/noise_token.h"
#include "third_party/blink/public/mojom/helium_noise/noise_token.mojom-shared.h"

namespace mojo {

template <>
struct BLINK_COMMON_EXPORT
    EnumTraits<blink::mojom::HeliumNoiseFeature, blink::HeliumNoiseFeature> {
  static blink::mojom::HeliumNoiseFeature ToMojom(
      blink::HeliumNoiseFeature feature) {
    switch (feature) {
      case blink::HeliumNoiseFeature::kCanvas:
        return blink::mojom::HeliumNoiseFeature::kCanvas;
      case blink::HeliumNoiseFeature::kAudio:
        return blink::mojom::HeliumNoiseFeature::kAudio;
      case blink::HeliumNoiseFeature::kHardware:
        return blink::mojom::HeliumNoiseFeature::kHardware;
      case blink::HeliumNoiseFeature::kStrict:
        return blink::mojom::HeliumNoiseFeature::kStrict;
    }
    NOTREACHED();
  }

  static blink::HeliumNoiseFeature FromMojom(
      blink::mojom::HeliumNoiseFeature input) {
    switch (input) {
      case blink::mojom::HeliumNoiseFeature::kCanvas:
        return blink::HeliumNoiseFeature::kCanvas;
      case blink::mojom::HeliumNoiseFeature::kAudio:
        return blink::HeliumNoiseFeature::kAudio;
      case blink::mojom::HeliumNoiseFeature::kHardware:
        return blink::HeliumNoiseFeature::kHardware;
      case blink::mojom::HeliumNoiseFeature::kStrict:
        return blink::HeliumNoiseFeature::kStrict;
    }

    NOTREACHED();
  }
};

template <>
struct BLINK_COMMON_EXPORT StructTraits<blink::mojom::HeliumNoiseTokenDataView,
                                        blink::HeliumNoiseToken> {
  static uint64_t value(const blink::HeliumNoiseToken& token) {
    return token.Value();
  }

  static bool Read(blink::mojom::HeliumNoiseTokenDataView data,
                   blink::HeliumNoiseToken* out) {
    *out = blink::HeliumNoiseToken(data.value());
    return true;
  }
};

}  // namespace mojo

#endif  // THIRD_PARTY_BLINK_PUBLIC_COMMON_HELIUM_NOISE_NOISE_TOKEN_MOJOM_TRAITS_H_

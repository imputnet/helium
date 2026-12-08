// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_HELIUM_SERVICES_TRANSLATION_PACKS_H_
#define COMPONENTS_HELIUM_SERVICES_TRANSLATION_PACKS_H_

#include <array>
#include <cstdint>
#include <string_view>

#include "base/component_export.h"
#include "base/containers/span.h"

namespace helium {

// A model that translates from one language to another, which Helium services
// serve as a component. Languages are named like Firefox's models.
struct TranslationPack {
  std::string_view source_lang;
  std::string_view target_lang;
  // SHA-256 of the public key that the component is signed with.
  std::array<uint8_t, 32> public_key_sha;
};

COMPONENT_EXPORT(HELIUM)
base::span<const TranslationPack> GetTranslationPacks();

// Whether a component with |public_key_sha| is a translation pack.
COMPONENT_EXPORT(HELIUM)
bool IsTranslationPack(base::span<const uint8_t> public_key_sha);

}  // namespace helium

#endif  // COMPONENTS_HELIUM_SERVICES_TRANSLATION_PACKS_H_

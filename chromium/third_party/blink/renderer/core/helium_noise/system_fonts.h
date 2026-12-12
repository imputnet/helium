// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_SYSTEM_FONTS_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_SYSTEM_FONTS_H_

#include "third_party/blink/renderer/core/core_export.h"
#include "third_party/blink/renderer/platform/wtf/text/atomic_string.h"

namespace blink {

class ExecutionContext;

// At the strict level a page only gets the fonts that come with the operating
// system when it asks for a font by name, so that the fonts a user installed
// do not show.
CORE_EXPORT bool HeliumAllowsSystemFont(const ExecutionContext* context,
                                        const AtomicString& family);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HELIUM_NOISE_SYSTEM_FONTS_H_

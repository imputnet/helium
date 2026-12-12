// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/system_fonts.h"

#include "brave/third_party/blink/renderer/brave_font_whitelist.h"
#include "third_party/blink/renderer/core/helium_noise/noise_level.h"
#include "third_party/blink/renderer/platform/language.h"

namespace blink {

bool HeliumAllowsSystemFont(const ExecutionContext* context,
                            const AtomicString& family) {
  return !HeliumNoiseStrict(context) ||
         brave::AllowFontByFamilyName(
             family, DefaultLanguage().GetString().DeprecatedSubstring(0, 2));
}

}  // namespace blink

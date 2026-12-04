// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <windows.h>

#include <cstdint>

#include "base/compiler_specific.h"
#include "base/containers/buffer_iterator.h"
#include "base/containers/span.h"
#include "base/i18n/win/embedded_i18n/language_selector.h"
#include "base/no_destructor.h"
#include "base/win/current_module.h"
#include "chrome/installer/helium_update_helper/helium_update_helper_internal.h"
#include "chrome/installer/util/installer_util_strings.h"

namespace helium_updater {

namespace {
constexpr base::i18n::LanguageSelector::LangToOffset kLanguageOffsets[] = {
#define HANDLE_LANGUAGE(l_, o_) {L## #l_, o_},
    DO_LANGUAGES
#undef HANDLE_LANGUAGE
};
}  // namespace

std::wstring LocalizedString(int base_message_id) {
  static base::NoDestructor<base::i18n::LanguageSelector> selector(
      std::wstring_view(), kLanguageOffsets);
  const UINT message_id = static_cast<UINT>(base_message_id) +
                          static_cast<UINT>(selector->offset());
  const WORD bundle_id = static_cast<WORD>((message_id >> 4) + 1);
  HRSRC res =
      ::FindResourceW(CURRENT_MODULE(), MAKEINTRESOURCEW(bundle_id), RT_STRING);
  if (!res) {
    return std::wstring();
  }

  HGLOBAL data = ::LoadResource(CURRENT_MODULE(), res);
  const auto* bytes =
      data ? static_cast<const uint8_t*>(::LockResource(data)) : nullptr;
  if (!bytes) {
    return std::wstring();
  }

  const DWORD size = ::SizeofResource(CURRENT_MODULE(), res);
  // SAFETY: LockResource() points at the start of `res`, which
  // SizeofResource() says is `size` bytes long.
  base::BufferIterator<const uint8_t> it(
      UNSAFE_BUFFERS(base::span(bytes, static_cast<size_t>(size))));
  for (UINT i = message_id & 0xF; i; --i) {
    if (const auto* length = it.Object<const WORD>()) {
      it.Span<wchar_t>(*length);
    }
  }

  if (const auto* length = it.Object<const WORD>(); length && *length) {
    if (auto str = it.Span<wchar_t>(*length); !str.empty()) {
      return std::wstring(str.data(), *length);
    }
  }

  return std::wstring();
}

}  // namespace helium_updater

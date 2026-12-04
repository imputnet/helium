// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <windows.h>

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <iterator>
#include <utility>

#include "base/base64.h"
#include "base/strings/string_util_win.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/installer/helium_update_helper/helium_update_helper_internal.h"
#include "third_party/boringssl/src/include/openssl/curve25519.h"

namespace helium_updater {

namespace {

bool SignerOrgMatches(PCCERT_CONTEXT cert) {
  wchar_t org[std::size(HELIUM_AUTHENTICODE_ORG) + 1] = {};
  ::CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, 0,
                       const_cast<char*>(szOID_ORGANIZATION_NAME), org,
                       std::size(org));
  return base::EqualsCaseInsensitiveASCII(org, HELIUM_AUTHENTICODE_ORG);
}

std::pair<bool, bool> VerifyAuthenticode(HANDLE file,
                                         const std::wstring& path) {
  WINTRUST_FILE_INFO file_info = {sizeof(file_info)};
  file_info.pcwszFilePath = path.c_str();
  if (file != INVALID_HANDLE_VALUE) {
    ::SetFilePointer(file, 0, nullptr, FILE_BEGIN);
  }
  file_info.hFile = file;

  WINTRUST_DATA data = {sizeof(data)};
  data.dwUIChoice = WTD_UI_NONE;
  data.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
  data.dwUnionChoice = WTD_CHOICE_FILE;
  data.pFile = &file_info;
  data.dwStateAction = WTD_STATEACTION_VERIFY;
  data.dwProvFlags = WTD_REVOCATION_CHECK_CHAIN;

  GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
  const HWND kNoUi = reinterpret_cast<HWND>(INVALID_HANDLE_VALUE);
  const LONG status = ::WinVerifyTrust(kNoUi, &action, &data);
  const bool trusted = status == ERROR_SUCCESS;
  bool org_matches = false;

  if (trusted) {
    CRYPT_PROVIDER_DATA* prov =
        WTHelperProvDataFromStateData(data.hWVTStateData);
    CRYPT_PROVIDER_SGNR* sgnr =
        prov ? WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0) : nullptr;
    CRYPT_PROVIDER_CERT* cert = (sgnr && sgnr->csCertChain > 0)
                                    ? WTHelperGetProvCertFromChain(sgnr, 0)
                                    : nullptr;
    if (cert && cert->pCert) {
      org_matches = SignerOrgMatches(cert->pCert);
    }
  } else {
    const DWORD last_error = ::GetLastError();
    LogEvent(EVENTLOG_ERROR_TYPE,
             base::UTF8ToWide(base::StringPrintf(
                 "Authenticode check failed: status=0x%08lX last_error=0x%08lX",
                 status, last_error)));
  }

  data.dwStateAction = WTD_STATEACTION_CLOSE;
  ::WinVerifyTrust(kNoUi, &action, &data);
  return {trusted, org_matches};
}

bool VerifyEdDSA(base::span<const uint8_t> payload,
                 const std::string& signature_b64) {
  std::string signature;
  std::string pubkey;
  if (!base::Base64Decode(signature_b64, &signature) ||
      !base::Base64Decode(HELIUM_EDDSA_PUBKEY, &pubkey)) {
    return false;
  }

  if (signature.size() != 64 || pubkey.size() != 32 || payload.empty()) {
    return false;
  }

  return ED25519_verify(payload.data(), payload.size(),
                        reinterpret_cast<const uint8_t*>(signature.data()),
                        reinterpret_cast<const uint8_t*>(pubkey.data())) == 1;
}

}  // namespace

bool IsAcceptablePayloadPath(const base::FilePath& path) {
  return !path.empty() && path.IsAbsolute() && !path.IsNetwork();
}

bool VerifyPayload(HANDLE file,
                   const base::FilePath& path,
                   base::span<const uint8_t> bytes,
                   const std::string& signature_b64) {
  auto [trusted, org_matches] = VerifyAuthenticode(file, path.value());
  if (!trusted) {
    return false;
  }

  // Either O= must match expectations, or the EdDSA signature check must pass.
  // This is to allow rotating either component (similarly to Sparkle on Mac).
  return org_matches || VerifyEdDSA(bytes, signature_b64);
}

}  // namespace helium_updater

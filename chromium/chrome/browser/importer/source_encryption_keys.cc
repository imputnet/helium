// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/importer/source_encryption_keys.h"

#include <utility>

#include "base/files/file_util.h"
#include "base/functional/callback.h"
#include "base/json/json_reader.h"
#include "build/build_config.h"
#include "net/cookies/cookie_util.h"

#if BUILDFLAG(IS_WIN)
#include "base/files/file.h"
#include "base/files/file_path.h"
#endif

namespace importer {

bool IsChromiumBasedSource(const user_data_importer::SourceProfile& source) {
  switch (source.importer_type) {
    case user_data_importer::TYPE_CHROME:
    case user_data_importer::TYPE_EDGE_CHROMIUM:
    case user_data_importer::TYPE_VIVALDI:
    case user_data_importer::TYPE_OPERA:
    case user_data_importer::TYPE_YANDEX:
    case user_data_importer::TYPE_WHALE:
    case user_data_importer::TYPE_ARC:
    case user_data_importer::TYPE_BRAVE:
    case user_data_importer::TYPE_DIA:
    case user_data_importer::TYPE_PERPLEXITY_COMET:
      return true;
    default:
      return false;
  }
}

bool SupportsSourceCookieSettings(
    const user_data_importer::SourceProfile& source) {
  auto state = ReadLocalState(source);
  if (!state) {
    return false;
  }

#if BUILDFLAG(IS_WIN)
  if (state->FindStringByDottedPath("os_crypt.app_bound_encrypted_key")) {
    return false;
  }
#endif

  const auto* flags =
      state->FindListByDottedPath("browser.enabled_labs_experiments");
  if (!flags) {
    return true;
  }

  return (!flags->contains("bind-cookies-to-port@1") ||
          net::cookie_util::IsPortBoundCookiesEnabled()) &&
         (!flags->contains("bind-cookies-to-scheme@1") ||
          net::cookie_util::IsSchemeBoundCookiesEnabled());
}

CookieDatabaseStatus CheckSourceCookieDatabase(
    const user_data_importer::SourceProfile& source) {
#if BUILDFLAG(IS_WIN)
  // Newer versions keep cookies in Network/, older ones next to History.
  base::FilePath path =
      source.source_path.AppendASCII("Network").AppendASCII("Cookies");
  if (!base::PathExists(path)) {
    path = source.source_path.AppendASCII("Cookies");
  }
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (file.error_details() == base::File::FILE_ERROR_IN_USE) {
    return CookieDatabaseStatus::kLocked;
  }
#endif

  return SupportsSourceCookieSettings(source)
             ? CookieDatabaseStatus::kReady
             : CookieDatabaseStatus::kUnsupported;
}

// Reads the Local State of |source|. It sits in the user data directory,
// above the profile, except for browsers like Opera that keep their only
// profile in the user data directory.
std::optional<base::DictValue> ReadLocalState(
    const user_data_importer::SourceProfile& source) {
  base::FilePath path = source.source_path.AppendASCII("Local State");
  if (!base::PathExists(path)) {
    path = source.source_path.DirName().AppendASCII("Local State");
  }

  std::string local_state;
  if (!base::ReadFileToString(path, &local_state)) {
    return std::nullopt;
  }

  return base::JSONReader::ReadDict(local_state, base::JSON_PARSE_RFC);
}

#if !BUILDFLAG(IS_MAC) && !BUILDFLAG(IS_WIN) && !BUILDFLAG(IS_LINUX)
bool CanFetchSourceEncryptionKeys(
    const user_data_importer::SourceProfile& source) {
  return false;
}

base::OnceClosure FetchSourceEncryptionKeys(
    const user_data_importer::SourceProfile& source,
    SourceEncryptionKeysCallback callback) {
  std::move(callback).Run({});
  return {};
}
#endif

}  // namespace importer

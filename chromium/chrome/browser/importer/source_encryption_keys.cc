// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/importer/source_encryption_keys.h"

#include <utility>

#include "base/functional/callback.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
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

bool IsSourceCookieDatabaseLocked(
    const user_data_importer::SourceProfile& source) {
#if BUILDFLAG(IS_WIN)
  if (!IsChromiumBasedSource(source)) {
    return false;
  }
  // Newer versions keep cookies in Network/, older ones next to History.
  base::FilePath path =
      source.source_path.AppendASCII("Network").AppendASCII("Cookies");
  if (!base::PathExists(path)) {
    path = source.source_path.AppendASCII("Cookies");
  }
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  return file.error_details() == base::File::FILE_ERROR_IN_USE;
#else
  return false;
#endif
}

#if !BUILDFLAG(IS_WIN)
bool UsesAppBoundEncryption(const user_data_importer::SourceProfile& source) {
  return false;
}
#endif

#if !BUILDFLAG(IS_MAC) && !BUILDFLAG(IS_WIN) && !BUILDFLAG(IS_LINUX)
bool CanFetchSourceEncryptionKeys(
    const user_data_importer::SourceProfile& source) {
  return false;
}

void FetchSourceEncryptionKeys(const user_data_importer::SourceProfile& source,
                               SourceEncryptionKeysCallback callback) {
  std::move(callback).Run({});
}
#endif

}  // namespace importer

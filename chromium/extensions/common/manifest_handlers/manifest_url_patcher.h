// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_
#define EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_

namespace extension_urls {

extern const char kChromeWebstoreCleanUpdateURL[];

GURL GetOriginalWebstoreUpdateUrl();
bool CanPatchUpdateUrl(const GURL& url);
GURL PatchUpdateUrl(const GURL& url);

}  // namespace extension_urls

#endif  // EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_

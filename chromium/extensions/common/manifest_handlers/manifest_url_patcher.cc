// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_
#define EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_

#include "extensions/common/extension_urls.h"
#include "url/gurl.h"
#include "base/notreached.h"

namespace extension_urls {

const char kChromeWebstoreCleanUpdateURL[] =
    "https://clients2.google.com/service/update2/crx";

GURL GetOriginalWebstoreUpdateUrl() {
    return GURL(kChromeWebstoreCleanUpdateURL);
}

bool CanPatchUpdateUrl(const GURL& url) {
    GURL chrome_webstore = GetOriginalWebstoreUpdateUrl();
    return chrome_webstore.host() == url.host();
}

GURL PatchUpdateUrl(const GURL& url) {
    GURL chrome_webstore = GetOriginalWebstoreUpdateUrl();
    if (chrome_webstore.host() == url.host()) {
        return GetDefaultWebstoreUpdateUrl();
    }

    NOTREACHED();
}

}  // namespace extension_urls

#endif  // EXTENSIONS_COMMON_MANIFEST_HANDLERS_MANIFEST_URL_PATCHER_H_

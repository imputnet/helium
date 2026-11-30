// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_H_
#define CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_H_

#include "components/content_settings/core/common/content_settings.h"

namespace content {
class RenderFrameHost;
}

namespace helium {

// Returns the Widevine setting for `frame`'s origin. A document-level
// restriction takes precedence over site grants.
ContentSetting GetWidevineSiteSetting(content::RenderFrameHost& frame);

// Removes Widevine and withdraws consent once the user turns off protected
// content.
void OnProtectedContentChanged();

// True once the user has consented to Widevine and allowed it for the site.
bool IsWidevineAllowed(content::RenderFrameHost& frame);

}  // namespace helium

#endif  // CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_H_

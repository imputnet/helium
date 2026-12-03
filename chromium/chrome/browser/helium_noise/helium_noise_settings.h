// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_HELIUM_NOISE_HELIUM_NOISE_SETTINGS_H_
#define CHROME_BROWSER_HELIUM_NOISE_HELIUM_NOISE_SETTINGS_H_

class GURL;

namespace content {
class BrowserContext;
}

namespace helium_noise {

enum class HeliumNoiseState {
  kUnavailable,
  kGloballyDisabled,
  kDisabledForSite,
  kEnabled,
};

HeliumNoiseState GetHeliumNoiseState(
    content::BrowserContext* browser_context,
    const GURL& url);

bool IsHeliumNoiseEnabled(content::BrowserContext* browser_context,
                          const GURL& url);

bool CanSetHeliumNoiseForOrigin(const GURL& url);

void SetHeliumNoiseEnabledForOrigin(content::BrowserContext* browser_context,
                                    const GURL& url,
                                    bool enabled);

}  // namespace helium_noise

#endif  // CHROME_BROWSER_HELIUM_NOISE_HELIUM_NOISE_SETTINGS_H_

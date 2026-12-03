// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_service_factory.h"

#include <memory>

#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_selections.h"
#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_service.h"

namespace browser_shortcuts {

// static
BrowserShortcutService* BrowserShortcutServiceFactory::GetForProfile(
    Profile* profile) {
  return static_cast<BrowserShortcutService*>(
      GetInstance()->GetServiceForBrowserContext(profile, true));
}

// static
BrowserShortcutServiceFactory* BrowserShortcutServiceFactory::GetInstance() {
  static base::NoDestructor<BrowserShortcutServiceFactory> instance;
  return instance.get();
}

BrowserShortcutServiceFactory::BrowserShortcutServiceFactory()
    : ProfileKeyedServiceFactory(
          "BrowserShortcutService",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kRedirectedToOriginal)
              .WithGuest(ProfileSelection::kNone)
              .WithSystem(ProfileSelection::kNone)
              .WithAshInternals(ProfileSelection::kNone)
              .Build()) {}

std::unique_ptr<KeyedService>
BrowserShortcutServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);
  return std::make_unique<BrowserShortcutService>(profile->GetPrefs());
}

}  // namespace browser_shortcuts

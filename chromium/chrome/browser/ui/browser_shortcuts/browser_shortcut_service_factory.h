// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_FACTORY_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_FACTORY_H_

#include <memory>

#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"

class Profile;

namespace content {
class BrowserContext;
}

namespace browser_shortcuts {

class BrowserShortcutService;

class BrowserShortcutServiceFactory : public ProfileKeyedServiceFactory {
 public:
  static BrowserShortcutService* GetForProfile(Profile* profile);
  static BrowserShortcutServiceFactory* GetInstance();

 private:
  friend base::NoDestructor<BrowserShortcutServiceFactory>;

  BrowserShortcutServiceFactory();
  ~BrowserShortcutServiceFactory() override = default;

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace browser_shortcuts

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_FACTORY_H_

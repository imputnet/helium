// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_HELIUM_PINS_UTIL_H_
#define CHROME_BROWSER_UI_TABS_HELIUM_PINS_UTIL_H_

#include <set>
#include <vector>

#include "components/tabs/public/tab_interface.h"

class BrowserWindowInterface;
class GURL;
class Profile;
class TabStripModel;

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

// Persistent pinned tabs: pins are shared by all normal windows of a profile,
// survive restarts, and are hibernated instead of closed.
namespace helium_pins {

class HeliumPinsTabController;

bool ArePersistentPinsEnabled(Profile* profile);

// Returns whether browser keeps persistent pins: only normal windows do.
bool HasPersistentPins(BrowserWindowInterface* browser);

// Returns the controller of tab if it is pinned, belongs to its profile's pin
// list, and its window keeps persistent pins.
HeliumPinsTabController* GetPersistentPinController(tabs::TabInterface* tab);
bool IsPersistentPin(tabs::TabInterface* tab);

// Returns whether contents is hibernated: discarded, or restored but not
// loaded yet.
bool IsHibernated(content::WebContents* contents);

// Returns whether activating the tab at index of model would show a hibernated
// pin, which loads it: the tab itself, or another pane of its split.
bool WouldShowHibernatedPin(const TabStripModel& model, int index);

// Activates another loaded tab if the active one is among closing. Hibernated
// pins are never loaded for this. Without such a tab, a New Tab is opened if
// keep_window or a loaded pin is left, and otherwise the window is closed,
// unless windows stay open without tabs. Returns false if the window is closed.
bool ActivateReplacementTab(BrowserWindowInterface* browser,
                            const std::set<tabs::TabInterface*>& closing,
                            bool keep_window);

// Returns the URL that pinning the tab holding contents would capture.
GURL GetPinnableUrl(content::WebContents* contents);

// Returns the URL of the page that url shows, which differs from it for source
// views.
GURL GetPageUrl(const GURL& url);

// Returns whether url is a web page, or the source view of one, on another
// origin than the pinned URL of the persistent pin tab, which opens in a new
// tab instead of in the pin. Other URLs stay in the pin, e.g. data: URLs, which
// pages can't open as a whole page, or external protocols, which open in
// another app.
bool IsOutsidePin(tabs::TabInterface* tab, const GURL& url);

// Handles the user closing tab_handles in browser: persistent pins and
// their split partners are hibernated instead. When the active tab goes away,
// a loaded tab takes its place. If none is left, hibernating the last loaded
// pin opens a New Tab, and closing the last unpinned tab closes the window,
// unless windows stay open without tabs. Returns the tabs that should still be
// closed.
std::vector<tabs::TabHandle> HandleUserClosingTabs(
    BrowserWindowInterface* browser,
    std::vector<tabs::TabHandle> tab_handles);

// Hibernates the persistent pin tab once it's no longer visible, after the
// page's beforeunload handlers ran. Once hibernated, it returns to its pinned
// URL when activated again.
void ScheduleHibernation(tabs::TabInterface* tab);

// Called when the beforeunload handlers of contents are done. Returns whether
// they ran to hibernate a pin, which then happens if proceed. Returns false
// if the window is closing instead.
bool HandleBeforeUnloadFired(content::WebContents* contents,
                             bool proceed,
                             bool closing_window);

// Returns whether the persistent pin tab can be navigated back to its pinned
// URL, and does so.
bool CanReturnToPinnedUrl(tabs::TabInterface* tab);
void ReturnToPinnedUrl(tabs::TabInterface* tab);

// Returns whether the current URL of the persistent pin tab can become its
// pinned URL, and makes it so in all windows.
bool CanUseCurrentUrlAsPinnedUrl(tabs::TabInterface* tab);
void UseCurrentUrlAsPinnedUrl(tabs::TabInterface* tab);

// Returns the URL of the page that handle navigates to, as GetPinnableUrl()
// would once it's shown, e.g. the view-source: URL of a source view.
GURL GetPinnableUrlForNavigation(content::NavigationHandle& handle);

}  // namespace helium_pins

#endif  // CHROME_BROWSER_UI_TABS_HELIUM_PINS_UTIL_H_

// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_EXTENSIONS_UBLOCK_LEGACY_ID_MIGRATION_H_
#define CHROME_BROWSER_EXTENSIONS_UBLOCK_LEGACY_ID_MIGRATION_H_

class Profile;

namespace content {
class BrowserURLHandler;
}  // namespace content

namespace helium {

// Points URLs of uBlock Origin's pages under its legacy id at the new id.
void AddUBlockOriginLegacyURLHandler(content::BrowserURLHandler* handler);

// Moves uBlock Origin's prefs and chrome.storage data from its legacy id to the
// id of its component updates, then clears what is left under the legacy id.
// Must run before ExtensionPrefs loads, so that uBlock Origin's prefs, and the
// browser prefs that it controls, only ever load under one id.
void MigrateUBlockOriginLegacyId(Profile* profile);

}  // namespace helium

#endif  // CHROME_BROWSER_EXTENSIONS_UBLOCK_LEGACY_ID_MIGRATION_H_

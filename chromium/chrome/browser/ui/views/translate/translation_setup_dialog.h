// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TRANSLATE_TRANSLATION_SETUP_DIALOG_H_
#define CHROME_BROWSER_UI_VIEWS_TRANSLATE_TRANSLATION_SETUP_DIALOG_H_

#include <string>

#include "components/translate/core/browser/translation_provider.h"

namespace content {
class WebContents;
}

// Asks whether to set up translating between two languages in a bubble on the
// translate button, and shows how far setup is once the user agrees.
void ShowTranslationSetupDialog(
    content::WebContents* web_contents,
    const std::u16string& source_language,
    const std::u16string& target_language,
    const translate::TranslationProvider::Setup& setup,
    translate::TranslationProvider::StartSetupCallback start_setup,
    translate::TranslationProvider::PrepareCallback callback);

#endif  // CHROME_BROWSER_UI_VIEWS_TRANSLATE_TRANSLATION_SETUP_DIALOG_H_

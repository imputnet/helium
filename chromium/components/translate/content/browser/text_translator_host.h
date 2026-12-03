// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_TRANSLATE_CONTENT_BROWSER_TEXT_TRANSLATOR_HOST_H_
#define COMPONENTS_TRANSLATE_CONTENT_BROWSER_TEXT_TRANSLATOR_HOST_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/self_deleting.h"
#include "components/translate/content/common/translate.mojom.h"
#include "content/public/browser/document_service.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace translate {

class TranslationProvider;
class TranslationSession;

// Passes page text from TranslateAgent to the TranslationProvider.
class TextTranslatorHost final
    : public content::DocumentService<mojom::TextTranslator> {
 public:
  // Binds |receiver| for the primary main frame if a provider is available.
  static void Create(content::RenderFrameHost* render_frame_host,
                     mojo::PendingReceiver<mojom::TextTranslator> receiver);

  // Use Create() instead; the pass key restricts construction to
  // base::MakeSelfDeleting().
  TextTranslatorHost(content::RenderFrameHost& render_frame_host,
                     mojo::PendingReceiver<mojom::TextTranslator> receiver,
                     TranslationProvider& provider,
                     base::SelfDeletingPassKey key);

  TextTranslatorHost(const TextTranslatorHost&) = delete;
  TextTranslatorHost& operator=(const TextTranslatorHost&) = delete;

  // mojom::TextTranslator:
  void TranslateText(const std::string& source_lang,
                     const std::string& target_lang,
                     std::vector<mojom::TextSegmentPtr> segments,
                     TranslateTextCallback callback) override;

 private:
  ~TextTranslatorHost() override;

  // The provider chosen when the page connected. The page keeps using it, so
  // its text can't move to another provider, e.g. off the device, unnoticed.
  const raw_ref<TranslationProvider> provider_;

  // Started with the first batch of the document.
  std::unique_ptr<TranslationSession> session_;
};

}  // namespace translate

#endif  // COMPONENTS_TRANSLATE_CONTENT_BROWSER_TEXT_TRANSLATOR_HOST_H_

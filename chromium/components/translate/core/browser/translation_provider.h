// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_TRANSLATE_CORE_BROWSER_TRANSLATION_PROVIDER_H_
#define COMPONENTS_TRANSLATE_CORE_BROWSER_TRANSLATION_PROVIDER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/byte_size.h"
#include "base/functional/callback.h"
#include "components/translate/core/common/translate_errors.h"

class GURL;
class PrefService;

namespace translate {

// Part of a sentence, split where inline elements such as links start and
// end. Runs that aren't translated, like code, are still sent so that the
// provider sees the whole sentence.
struct TranslationRun {
  std::u16string text;
  bool translate = true;
};

// A sentence or paragraph of a page, or the value of an attribute.
struct TranslationSegment {
  TranslationSegment();
  TranslationSegment(TranslationSegment&&);
  TranslationSegment& operator=(TranslationSegment&&);
  ~TranslationSegment();

  std::vector<TranslationRun> runs;
  // The lowercase tag of the element the text belongs to, e.g. "p", "h1",
  // "button" or "title", or empty if unknown.
  std::string element;
  // The attribute the text comes from, e.g. "alt", or empty for element text.
  std::string attribute;
};

struct TranslationRequest {
  TranslationRequest();
  TranslationRequest(TranslationRequest&&);
  TranslationRequest& operator=(TranslationRequest&&);
  ~TranslationRequest();

  // Translate language codes. |source_lang| is "auto" when the page language
  // is unknown, in which case the provider detects it.
  std::string source_lang;
  std::string target_lang;
  // In page order, so that neighboring segments give each other context.
  std::vector<TranslationSegment> segments;
};

// The translation of each run of each segment of a request. Strings for runs
// that aren't translated are ignored, and empty strings keep the original.
using TranslationResult = std::vector<std::vector<std::u16string>>;

// Translates one document. Lives as long as the document, so it can keep state
// across batches.
class TranslationSession {
 public:
  // |translations| is nullopt on failure. |source_lang| is the language that
  // was translated from.
  using TranslateCallback = base::OnceCallback<void(
      const std::optional<TranslationResult>& translations,
      const std::string& source_lang,
      TranslateErrors error)>;

  virtual ~TranslationSession() = default;

  // Can do its work elsewhere, e.g. in a utility process, but replies on the
  // calling sequence. Runs |callback| unless the session is destroyed first.
  virtual void Translate(const TranslationRequest& request,
                         TranslateCallback callback) = 0;
};

// For providers that translate plain strings. Each translated run is sent on
// its own, so these never deal with segments.
class PlainTextTranslationSession : public TranslationSession {
 public:
  // |translations| matches the requested texts in order, or is nullopt on
  // failure.
  using TextsCallback = base::OnceCallback<void(
      const std::optional<std::vector<std::u16string>>& translations,
      const std::string& source_lang,
      TranslateErrors error)>;

  // TranslationSession:
  void Translate(const TranslationRequest& request,
                 TranslateCallback callback) final;

 protected:
  virtual void TranslateTexts(const std::string& source_lang,
                              const std::string& target_lang,
                              std::vector<std::u16string> texts,
                              TextsCallback callback) = 0;
};

// How much text a provider is sent at once, with characters counted across all
// runs in UTF-16 code units. Smaller batches show the first translations
// sooner, larger ones take fewer requests.
struct TranslationBatchLimits {
  size_t max_segments = 50;
  size_t max_characters = 5000;
};

// Translates pages in place of the Google Translate Element. Only used on the
// UI thread.
class TranslationProvider {
 public:
  virtual ~TranslationProvider() = default;

  // Identifies the provider in prefs, so it has to stay the same.
  virtual std::string GetId() const = 0;

  // Shown in settings when there's more than one provider to choose from.
  virtual std::u16string GetName() const = 0;

  // Whether the provider can translate right now.
  virtual bool IsAvailable() const = 0;

  // Whether page text is sent off the device. Translation is only offered by
  // default for providers that keep it local.
  virtual bool SendsTextOffDevice() const = 0;

  enum class PairState {
    kUnknown,
    kReady,
    // Needs something first, e.g. downloading models.
    kNeedsSetup,
    kUnsupported,
  };

  // Best guess from what the provider already knows, for deciding what to
  // offer, e.g. while offline. PrepareTranslation() is what actually checks.
  virtual PairState GetPairState(const std::string& source_lang,
                                 const std::string& target_lang) const;

  enum class PrepareResult {
    kReady,
    // The user didn't want the setup the pair needs.
    kDeclined,
    kFailed,
    kUnsupported,
  };
  using PrepareCallback = base::OnceCallback<void(PrepareResult)>;

  // What a language pair needs before the provider can translate it.
  struct Setup {
    enum class Kind {
      // Models that the provider downloads once the user agrees.
      kDownload,
      // Languages that the user installs in the system settings.
      kSystemSettings,
    };

    Kind kind = Kind::kDownload;
    // Roughly how much is downloaded for kDownload.
    base::ByteSize download_size;
  };

  // Reports how far setup is, e.g. how much of a download is done.
  using SetupProgressCallback =
      base::RepeatingCallback<void(base::ByteSize done, base::ByteSize total)>;
  // Starts setup, which reports its progress and then whether it succeeded.
  using StartSetupCallback =
      base::OnceCallback<void(SetupProgressCallback,
                              base::OnceCallback<void(bool)>)>;
  // Asks the user to agree to |setup|. If they do, runs the StartSetupCallback
  // and shows its progress, then runs the PrepareCallback with the outcome.
  using ConfirmSetupCallback = base::OnceCallback<
      void(const Setup& setup, StartSetupCallback, PrepareCallback)>;

  // Called before every page translation, with |source_lang| "und" if the
  // page language is unknown. Sets the pair up if needed, asking the user
  // through |confirm_setup|. |prefs| are the profile's, and only valid during
  // the call.
  virtual void PrepareTranslation(const std::string& source_lang,
                                  const std::string& target_lang,
                                  const PrefService& prefs,
                                  ConfirmSetupCallback confirm_setup,
                                  PrepareCallback callback);

  virtual TranslationBatchLimits GetBatchLimits() const;

  virtual std::unique_ptr<TranslationSession> StartSession(const GURL& url) = 0;
};

// Adds |provider| after the ones registered before it. Must be called before
// profiles are created, as their default translate prefs depend on it.
void RegisterTranslationProvider(std::unique_ptr<TranslationProvider> provider);

// Whether a provider is registered and kHeliumTranslate is enabled, even if
// none is available right now. For UI that is built once, like browser actions.
bool HasTranslationProvider();

// The registered providers, or none if kHeliumTranslate is disabled.
std::vector<TranslationProvider*> GetTranslationProviders();

// Returns the first available provider, which is used until the user picks
// one, or nullptr if there is none.
TranslationProvider* GetDefaultTranslationProvider();

// Returns the provider picked in |prefs|, or the default one if it isn't
// registered. Returns nullptr if that provider isn't available.
TranslationProvider* GetTranslationProvider(const PrefService& prefs);

}  // namespace translate

#endif  // COMPONENTS_TRANSLATE_CORE_BROWSER_TRANSLATION_PROVIDER_H_

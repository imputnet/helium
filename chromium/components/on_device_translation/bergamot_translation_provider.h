// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_ON_DEVICE_TRANSLATION_BERGAMOT_TRANSLATION_PROVIDER_H_
#define COMPONENTS_ON_DEVICE_TRANSLATION_BERGAMOT_TRANSLATION_PROVIDER_H_

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/on_device_translation/public/mojom/on_device_translation_service.mojom.h"
#include "components/on_device_translation/public/mojom/translator.mojom.h"
#include "components/translate/core/browser/translation_provider.h"
#include "mojo/public/cpp/bindings/remote.h"

class PrefService;

namespace component_updater {
class ComponentUpdateService;
}

namespace helium {
struct TranslationPack;
}

namespace on_device_translation {

// Translates pages with bergamot in the on-device translation service, using
// Firefox's models. Each model is a component that is only downloaded once
// the user agrees to it, when they first translate between its languages, and
// removed again when it isn't used for a while.
class BergamotTranslationProvider : public translate::TranslationProvider {
 public:
  BergamotTranslationProvider(
      component_updater::ComponentUpdateService* component_updater,
      PrefService* local_state);
  ~BergamotTranslationProvider() override;

  BergamotTranslationProvider(const BergamotTranslationProvider&) = delete;
  BergamotTranslationProvider& operator=(const BergamotTranslationProvider&) =
      delete;

  // translate::TranslationProvider:
  bool IsAvailable() const override;
  bool SendsTextOffDevice() const override;
  PairState GetPairState(const std::string& source_lang,
                         const std::string& target_lang) const override;
  void PrepareTranslation(const std::string& source_lang,
                          const std::string& target_lang,
                          const PrefService& prefs,
                          ConfirmSetupCallback confirm_setup,
                          PrepareCallback callback) override;
  std::unique_ptr<translate::TranslationSession> StartSession(
      const GURL& url) override;
  void GetDownloadedModels(
      base::OnceCallback<void(std::vector<DownloadedModel>)> callback) override;
  void RemoveDownloadedModel(const std::string& source_lang,
                             const std::string& target_lang,
                             base::OnceClosure callback) override;

 private:
  class Session;

  using LanguagePair = std::pair<std::string, std::string>;
  using TextsCallback = translate::PlainTextTranslationSession::TextsCallback;
  using InstallCallback = base::OnceCallback<void(bool)>;

  // Translates for all sessions, which share the service and its translators.
  // With |html|, |texts| and the translations are HTML.
  void Translate(const std::string& source_lang,
                 const std::string& target_lang,
                 std::vector<std::u16string> texts,
                 bool html,
                 TextsCallback callback);

  // Returns the packs to translate with in order, which is empty if there are
  // none.
  std::vector<const helium::TranslationPack*> GetRoute(
      const std::string& source_lang,
      const std::string& target_lang) const;

  // Whether the user agreed to download |pack|. Each pack they agreed to has
  // its last use recorded, until it's removed.
  bool IsAgreed(const helium::TranslationPack& pack) const;
  void MarkPacksUsed(const std::vector<const helium::TranslationPack*>& packs);

  void RegisterPack(const helium::TranslationPack* pack,
                    base::OnceClosure callback);
  void OnStartupPackRegistered(const helium::TranslationPack* pack,
                               bool expired);
  void InstallPacks(std::vector<const helium::TranslationPack*> packs,
                    SetupProgressCallback progress_callback,
                    InstallCallback callback);
  void InstallPack(const helium::TranslationPack* pack,
                   InstallCallback callback);
  void UpdatePack(const helium::TranslationPack* pack,
                  InstallCallback callback);
  void OnPackUpdated(const helium::TranslationPack* pack,
                     InstallCallback callback,
                     bool success);
  void OnPackReady(const helium::TranslationPack* pack,
                   const base::FilePath& install_dir);
  // Unregisters |pack|, which deletes its files, and forgets that the user
  // agreed to it.
  void ForgetPack(const helium::TranslationPack* pack);

  void LaunchService();
  void OnServiceDisconnected();

  const raw_ptr<component_updater::ComponentUpdateService> component_updater_;
  const raw_ptr<PrefService> local_state_;
  std::map<const helium::TranslationPack*, base::FilePath> installed_packs_;

  mojo::Remote<mojom::OnDeviceTranslationService> service_;
  std::map<LanguagePair, mojo::Remote<mojom::OnDeviceTranslator>> translators_;

  base::WeakPtrFactory<BergamotTranslationProvider> weak_ptr_factory_{this};
};

}  // namespace on_device_translation

#endif  // COMPONENTS_ON_DEVICE_TRANSLATION_BERGAMOT_TRANSLATION_PROVIDER_H_

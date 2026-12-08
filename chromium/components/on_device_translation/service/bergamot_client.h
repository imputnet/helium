// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_ON_DEVICE_TRANSLATION_SERVICE_BERGAMOT_CLIENT_H_
#define COMPONENTS_ON_DEVICE_TRANSLATION_SERVICE_BERGAMOT_CLIENT_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/types/expected.h"
#include "components/on_device_translation/public/mojom/on_device_translation_service.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "third_party/bergamot/helium/bergamot_engine.h"

namespace on_device_translation {

// Translates with bergamot-translator and Firefox's models. Each package
// holds the model that translates from its first language to its second.
// Languages without a model between them are translated through English.
class BergamotClient {
 public:
  class Translator {
   public:
    Translator(bergamot::Engine& engine,
               std::shared_ptr<bergamot::Model> model,
               std::shared_ptr<bergamot::Model> pivot_model);
    ~Translator();

    Translator(const Translator&) = delete;
    Translator& operator=(const Translator&) = delete;

    // With |html|, |texts| and the translations are HTML.
    std::optional<std::vector<std::string>> Translate(
        std::vector<std::string> texts,
        bool html);

   private:
    const raw_ref<bergamot::Engine> engine_;
    const std::shared_ptr<bergamot::Model> model_;
    const std::shared_ptr<bergamot::Model> pivot_model_;
  };

  BergamotClient();
  ~BergamotClient();

  BergamotClient(const BergamotClient&) = delete;
  BergamotClient& operator=(const BergamotClient&) = delete;

  void SetConfig(mojom::OnDeviceTranslationServiceConfigPtr config);

  bool CanTranslate(const std::string& source_lang,
                    const std::string& target_lang) const;

  // The translator shares this client's engine, so it mustn't outlive it.
  base::expected<std::unique_ptr<Translator>, mojom::CreateTranslatorResult>
  GetTranslator(const std::string& source_lang, const std::string& target_lang);

 private:
  using LanguagePair = std::pair<std::string, std::string>;

  // Returns the packages to translate with in order, which is empty if there
  // are none.
  std::vector<LanguagePair> GetRoute(const std::string& source_lang,
                                     const std::string& target_lang) const;

  std::shared_ptr<bergamot::Model> GetModel(const LanguagePair& languages);

  bergamot::Engine engine_;
  mojo::Remote<mojom::FileOperationProxy> file_operation_proxy_;
  std::map<LanguagePair, uint32_t> package_indices_;
  std::map<LanguagePair, std::shared_ptr<bergamot::Model>> models_;
};

}  // namespace on_device_translation

#endif  // COMPONENTS_ON_DEVICE_TRANSLATION_SERVICE_BERGAMOT_CLIENT_H_

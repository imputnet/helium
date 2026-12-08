// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/on_device_translation/bergamot_translation_provider.h"

#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "base/barrier_callback.h"
#include "base/byte_size.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/language_tag.h"
#include "base/i18n/tag_converters.h"
#include "base/json/values_util.h"
#include "base/memory/raw_ref.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "components/component_updater/component_installer.h"
#include "components/component_updater/component_updater_service.h"
#include "components/crx_file/id_util.h"
#include "components/helium_services/helium_services_helpers.h"
#include "components/helium_services/translation_packs.h"
#include "components/on_device_translation/public/pref_names.h"
#include "components/on_device_translation/service/file_operation_proxy_impl.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/translate/core/common/translate_errors.h"
#include "components/translate/core/common/translate_language_matcher.h"
#include "components/update_client/crx_update_item.h"
#include "content/public/browser/service_process_host.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"

namespace {

// Identifies a pack, in prefs::kTranslationModelsLastUsed and where it's
// installed.
std::string GetPackKey(const helium::TranslationPack& pack) {
  return base::StrCat({pack.source_lang, "-", pack.target_lang});
}

std::string GetComponentId(const helium::TranslationPack& pack) {
  return crx_file::id_util::GenerateIdFromHash(pack.public_key_sha);
}

}  // namespace

namespace component_updater {

// Installs one of the translation packs from Helium services.
class BergamotPackInstallerPolicy : public ComponentInstallerPolicy {
 public:
  using ReadyCallback = base::RepeatingCallback<void(const base::FilePath&)>;

  BergamotPackInstallerPolicy(const helium::TranslationPack& pack,
                              ReadyCallback ready_callback)
      : pack_(pack), ready_callback_(std::move(ready_callback)) {}
  ~BergamotPackInstallerPolicy() override = default;

  static void UpdateOnDemand(ComponentUpdateService* component_updater,
                             const helium::TranslationPack& pack,
                             base::OnceCallback<void(bool)> callback) {
    component_updater->GetOnDemandUpdater().OnDemandUpdate(
        GetComponentId(pack), OnDemandUpdater::Priority::FOREGROUND,
        base::BindOnce(
            [](base::OnceCallback<void(bool)> callback,
               update_client::Error error) {
              std::move(callback).Run(error == update_client::Error::NONE);
            },
            std::move(callback)));
  }

  // ComponentInstallerPolicy:
  bool SupportsGroupPolicyEnabledComponentUpdates() const override {
    return false;
  }

  bool RequiresNetworkEncryption() const override { return false; }

  update_client::CrxInstaller::Result OnCustomInstall(
      const base::DictValue& manifest,
      const base::FilePath& install_dir) override {
    return update_client::CrxInstaller::Result(0);
  }

  void OnCustomUninstall() override {}

  // Matches what BergamotClient loads.
  bool VerifyInstallation(const base::DictValue& manifest,
                          const base::FilePath& install_dir) const override {
    auto exists = [&](const char* name) {
      return base::PathExists(install_dir.AppendASCII(name));
    };

    return exists("model.bin") && exists("lex.bin") &&
           (exists("vocab.spm") ||
            (exists("srcvocab.spm") && exists("trgvocab.spm")));
  }

  void ComponentReady(const base::Version& version,
                      const base::FilePath& install_dir,
                      base::DictValue manifest) override {
    ready_callback_.Run(install_dir);
  }

  base::FilePath GetRelativeInstallDir() const override {
    return base::FilePath(FILE_PATH_LITERAL("TranslationModels"))
        .AppendASCII(GetPackKey(*pack_));
  }

  void GetHash(std::vector<uint8_t>* hash) const override {
    hash->assign(pack_->public_key_sha.begin(), pack_->public_key_sha.end());
  }

  std::string GetName() const override {
    return base::StrCat({"Translation Model (", GetPackKey(*pack_), ")"});
  }

  update_client::InstallerAttributes GetInstallerAttributes() const override {
    return {};
  }

 private:
  const raw_ref<const helium::TranslationPack> pack_;
  const ReadyCallback ready_callback_;
};

}  // namespace component_updater

namespace on_device_translation {

namespace {

using component_updater::BergamotPackInstallerPolicy;

// Must match kAutoDetectionLanguage in translate_agent.cc.
constexpr char kAutoLanguage[] = "auto";

// Models are only available to and from English.
constexpr char kPivotLanguage[] = "en";

// Roughly what a model with its vocabulary takes to download.
constexpr base::ByteSize kPackDownloadSize = base::MiB(25);

// Packs that aren't used for this long are removed.
constexpr base::TimeDelta kUnusedPackLifetime = base::Days(30);

// Packs are named like Firefox's models, e.g. "nb" for Norwegian where
// translate has "no".
std::string ToTranslateLanguage(std::string_view language) {
  std::optional<base::i18n::LanguageTag> tag =
      base::i18n::GetLanguageTagFromString(language);
  if (tag) {
    tag = translate::GetTranslateLanguageMatcher().Match(*tag);
  }

  return std::string(tag ? tag->tag_string() : language);
}

const helium::TranslationPack* FindPack(std::string_view source_lang,
                                        std::string_view target_lang) {
  using Packs = std::map<std::pair<std::string, std::string>,
                         const helium::TranslationPack*>;
  static const base::NoDestructor<Packs> packs([] {
    Packs packs;
    for (const helium::TranslationPack& pack : helium::GetTranslationPacks()) {
      packs.emplace(std::pair(ToTranslateLanguage(pack.source_lang),
                              ToTranslateLanguage(pack.target_lang)),
                    &pack);
    }

    return packs;
  }());

  const auto it =
      packs->find(std::pair(std::string(source_lang), std::string(target_lang)));
  return it == packs->end() ? nullptr : it->second;
}

// Reports how much of |packs| is downloaded, while it's alive.
class DownloadProgress
    : public component_updater::ComponentUpdateService::Observer {
 public:
  DownloadProgress(
      component_updater::ComponentUpdateService* component_updater,
      const std::vector<const helium::TranslationPack*>& packs,
      translate::TranslationProvider::SetupProgressCallback callback)
      : callback_(std::move(callback)) {
    for (const helium::TranslationPack* pack : packs) {
      bytes_[GetComponentId(*pack)] = {base::ByteSize(), kPackDownloadSize};
    }
    observation_.Observe(component_updater);
  }

  // component_updater::ComponentUpdateService::Observer:
  void OnEvent(const update_client::CrxUpdateItem& item) override {
    auto it = bytes_.find(item.id);
    if (it == bytes_.end() || item.downloaded_bytes < 0 ||
        item.total_bytes <= 0) {
      return;
    }

    it->second = {base::ByteSize(static_cast<uint64_t>(item.downloaded_bytes)),
                  base::ByteSize(static_cast<uint64_t>(item.total_bytes))};
    base::ByteSize downloaded;
    base::ByteSize total;
    for (const auto& [id, bytes] : bytes_) {
      downloaded += bytes.first;
      total += bytes.second;
    }
    callback_.Run(downloaded, total);
  }

 private:
  // Downloaded and total bytes by component ID.
  std::map<std::string, std::pair<base::ByteSize, base::ByteSize>> bytes_;
  translate::TranslationProvider::SetupProgressCallback callback_;
  base::ScopedObservation<component_updater::ComponentUpdateService,
                          component_updater::ComponentUpdateService::Observer>
      observation_{this};
};

std::vector<translate::TranslationProvider::DownloadedModel> ComputeModelSizes(
    std::vector<std::pair<translate::TranslationProvider::DownloadedModel,
                          base::FilePath>> models) {
  std::vector<translate::TranslationProvider::DownloadedModel> sized_models;
  for (auto& [model, install_dir] : models) {
    model.size = base::ByteSize(static_cast<uint64_t>(
        std::max<int64_t>(base::ComputeDirectorySize(install_dir), 0)));
    sized_models.push_back(std::move(model));
  }

  return sized_models;
}

void OnTranslated(
    size_t text_count,
    const std::string& source_lang,
    translate::PlainTextTranslationSession::TextsCallback callback,
    const std::optional<std::vector<std::string>>& outputs) {
  if (!outputs || outputs->size() != text_count) {
    std::move(callback).Run(std::nullopt, source_lang,
                            translate::TranslateErrors::TRANSLATION_ERROR);
    return;
  }

  std::vector<std::u16string> translations;
  translations.reserve(outputs->size());
  for (const std::string& output : *outputs) {
    translations.push_back(base::UTF8ToUTF16(output));
  }

  std::move(callback).Run(std::move(translations), source_lang,
                          translate::TranslateErrors::NONE);
}

}  // namespace

// Lets each page's session share the provider's service.
class BergamotTranslationProvider::Session
    : public translate::HtmlTranslationSession {
 public:
  explicit Session(base::WeakPtr<BergamotTranslationProvider> provider)
      : provider_(std::move(provider)) {}

 protected:
  // translate::PlainTextTranslationSession:
  void TranslateTexts(const std::string& source_lang,
                      const std::string& target_lang,
                      std::vector<std::u16string> texts,
                      TextsCallback callback) override {
    Send(source_lang, target_lang, std::move(texts), /*html=*/false,
         std::move(callback));
  }

  // translate::HtmlTranslationSession:
  void TranslateHtml(const std::string& source_lang,
                     const std::string& target_lang,
                     std::vector<std::u16string> html,
                     TextsCallback callback) override {
    Send(source_lang, target_lang, std::move(html), /*html=*/true,
         std::move(callback));
  }

 private:
  void Send(const std::string& source_lang,
            const std::string& target_lang,
            std::vector<std::u16string> texts,
            bool html,
            TextsCallback callback) {
    if (!provider_) {
      std::move(callback).Run(std::nullopt, source_lang,
                              translate::TranslateErrors::TRANSLATION_ERROR);
      return;
    }

    provider_->Translate(source_lang, target_lang, std::move(texts), html,
                         std::move(callback));
  }

  base::WeakPtr<BergamotTranslationProvider> provider_;
};

BergamotTranslationProvider::BergamotTranslationProvider(
    component_updater::ComponentUpdateService* component_updater,
    PrefService* local_state)
    : component_updater_(component_updater), local_state_(local_state) {
  // Packs the user agreed to are registered again, which finds them on disk
  // and keeps them up to date. Others are only registered once they agree.
  const base::DictValue& last_used =
      local_state_->GetDict(prefs::kTranslationModelsLastUsed);
  const base::Time unused_since = base::Time::Now() - kUnusedPackLifetime;
  for (const helium::TranslationPack& pack : helium::GetTranslationPacks()) {
    const base::Value* value = last_used.Find(GetPackKey(pack));
    if (!value) {
      continue;
    }

    const std::optional<base::Time> time = base::ValueToTime(value);
    RegisterPack(
        &pack,
        base::BindOnce(&BergamotTranslationProvider::OnStartupPackRegistered,
                       weak_ptr_factory_.GetWeakPtr(), &pack,
                       !time || *time < unused_since));
  }
}

BergamotTranslationProvider::~BergamotTranslationProvider() = default;

bool BergamotTranslationProvider::IsAvailable() const {
  return true;
}

bool BergamotTranslationProvider::SendsTextOffDevice() const {
  return false;
}

std::unique_ptr<translate::TranslationSession>
BergamotTranslationProvider::StartSession(const GURL& url) {
  return std::make_unique<Session>(weak_ptr_factory_.GetWeakPtr());
}

translate::TranslationProvider::PairState
BergamotTranslationProvider::GetPairState(
    const std::string& source_lang,
    const std::string& target_lang) const {
  const std::vector<const helium::TranslationPack*> route =
      GetRoute(source_lang, target_lang);
  if (route.empty()) {
    return PairState::kUnsupported;
  }

  const bool installed =
      std::ranges::all_of(route, [&](const helium::TranslationPack* pack) {
        return installed_packs_.contains(pack);
      });
  return installed ? PairState::kReady : PairState::kNeedsSetup;
}

void BergamotTranslationProvider::PrepareTranslation(
    const std::string& source_lang,
    const std::string& target_lang,
    const PrefService& prefs,
    ConfirmSetupCallback confirm_setup,
    PrepareCallback callback) {
  const std::vector<const helium::TranslationPack*> route =
      GetRoute(source_lang, target_lang);
  if (route.empty()) {
    std::move(callback).Run(PrepareResult::kUnsupported);
    return;
  }

  std::vector<const helium::TranslationPack*> installed;
  std::vector<const helium::TranslationPack*> missing;
  for (const helium::TranslationPack* pack : route) {
    (installed_packs_.contains(pack) ? installed : missing).push_back(pack);
  }

  MarkPacksUsed(installed);
  if (missing.empty()) {
    std::move(callback).Run(PrepareResult::kReady);
    return;
  }

  // The packs come from Helium services, which the user has to allow.
  if (!helium::ShouldAccessComponentUpdateService(prefs)) {
    std::move(callback).Run(PrepareResult::kFailed);
    return;
  }

  // Packs the user agreed to aren't asked about again, like ones that are
  // still being registered at startup.
  if (std::ranges::all_of(missing, [&](const helium::TranslationPack* pack) {
        return IsAgreed(*pack);
      })) {
    InstallPacks(std::move(missing), base::DoNothing(),
                 base::BindOnce(
                     [](PrepareCallback callback, bool installed) {
                       std::move(callback).Run(installed
                                                   ? PrepareResult::kReady
                                                   : PrepareResult::kFailed);
                     },
                     std::move(callback)));
    return;
  }

  Setup setup;
  setup.download_size = kPackDownloadSize * missing.size();
  std::move(confirm_setup)
      .Run(setup,
           base::BindOnce(&BergamotTranslationProvider::InstallPacks,
                          weak_ptr_factory_.GetWeakPtr(), std::move(missing)),
           std::move(callback));
}

void BergamotTranslationProvider::Translate(const std::string& source_lang,
                                            const std::string& target_lang,
                                            std::vector<std::u16string> texts,
                                            bool html,
                                            TextsCallback callback) {
  // TODO: detect the language, since models only exist for specific ones.
  if (source_lang == kAutoLanguage) {
    std::move(callback).Run(std::nullopt, source_lang,
                            translate::TranslateErrors::UNKNOWN_LANGUAGE);
    return;
  }

  if (!service_) {
    LaunchService();
  }

  const LanguagePair languages(source_lang, target_lang);
  mojo::Remote<mojom::OnDeviceTranslator>& translator = translators_[languages];
  if (!translator) {
    // Requests are queued until the translator is created. If that fails,
    // the translator disconnects, and they fail with it.
    service_->CreateTranslator(
        source_lang, target_lang, translator.BindNewPipeAndPassReceiver(),
        base::DoNothingAs<void(mojom::CreateTranslatorResult)>());
    translator.reset_on_disconnect();
  }

  std::vector<std::string> inputs;
  inputs.reserve(texts.size());
  for (const std::u16string& text : texts) {
    inputs.push_back(base::UTF16ToUTF8(text));
  }

  translator->TranslateBatch(
      std::move(inputs), html, mojo::WrapCallbackWithDefaultInvokeIfNotRun(
                             base::BindOnce(&OnTranslated, texts.size(),
                                            source_lang, std::move(callback)),
                             std::optional<std::vector<std::string>>()));
}

void BergamotTranslationProvider::GetDownloadedModels(
    base::OnceCallback<void(std::vector<DownloadedModel>)> callback) {
  const base::DictValue& last_used =
      local_state_->GetDict(prefs::kTranslationModelsLastUsed);
  std::vector<std::pair<DownloadedModel, base::FilePath>> models;
  for (const auto& [pack, install_dir] : installed_packs_) {
    DownloadedModel model;
    model.source_lang = ToTranslateLanguage(pack->source_lang);
    model.target_lang = ToTranslateLanguage(pack->target_lang);
    if (const base::Value* time = last_used.Find(GetPackKey(*pack))) {
      model.last_used = base::ValueToTime(time).value_or(base::Time());
    }

    models.emplace_back(std::move(model), install_dir);
  }

  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ComputeModelSizes, std::move(models)),
      std::move(callback));
}

void BergamotTranslationProvider::RemoveDownloadedModel(
    const std::string& source_lang,
    const std::string& target_lang,
    base::OnceClosure callback) {
  if (const helium::TranslationPack* pack =
          FindPack(source_lang, target_lang)) {
    ForgetPack(pack);
  }
  std::move(callback).Run();
}

std::vector<const helium::TranslationPack*>
BergamotTranslationProvider::GetRoute(const std::string& source_lang,
                                      const std::string& target_lang) const {
  if (const helium::TranslationPack* pack =
          FindPack(source_lang, target_lang)) {
    return {pack};
  }

  const helium::TranslationPack* to_pivot =
      FindPack(source_lang, kPivotLanguage);
  const helium::TranslationPack* from_pivot =
      FindPack(kPivotLanguage, target_lang);
  if (to_pivot && from_pivot) {
    return {to_pivot, from_pivot};
  }

  return {};
}

bool BergamotTranslationProvider::IsAgreed(
    const helium::TranslationPack& pack) const {
  return local_state_->GetDict(prefs::kTranslationModelsLastUsed)
      .contains(GetPackKey(pack));
}

void BergamotTranslationProvider::MarkPacksUsed(
    const std::vector<const helium::TranslationPack*>& packs) {
  ScopedDictPrefUpdate update(local_state_, prefs::kTranslationModelsLastUsed);
  for (const helium::TranslationPack* pack : packs) {
    update->Set(GetPackKey(*pack), base::TimeToValue(base::Time::Now()));
  }
}

void BergamotTranslationProvider::RegisterPack(
    const helium::TranslationPack* pack,
    base::OnceClosure callback) {
  base::MakeRefCounted<component_updater::ComponentInstaller>(
      std::make_unique<BergamotPackInstallerPolicy>(
          *pack, base::BindRepeating(&BergamotTranslationProvider::OnPackReady,
                                     weak_ptr_factory_.GetWeakPtr(), pack)))
      ->Register(component_updater_, std::move(callback));
}

void BergamotTranslationProvider::OnStartupPackRegistered(
    const helium::TranslationPack* pack,
    bool expired) {
  // Registering found the pack if it's on disk.
  if (expired || !installed_packs_.contains(pack)) {
    ForgetPack(pack);
  }
}

void BergamotTranslationProvider::InstallPacks(
    std::vector<const helium::TranslationPack*> packs,
    SetupProgressCallback progress_callback,
    InstallCallback callback) {
  // The user agreed to the packs, so they're kept from now on.
  MarkPacksUsed(packs);
  auto barrier = base::BarrierCallback<bool>(
      packs.size(),
      base::BindOnce(
          [](std::unique_ptr<DownloadProgress> progress,
             InstallCallback callback, const std::vector<bool>& results) {
            std::move(callback).Run(std::ranges::all_of(
                results, [](bool installed) { return installed; }));
          },
          std::make_unique<DownloadProgress>(component_updater_, packs,
                                             std::move(progress_callback)),
          std::move(callback)));
  for (const helium::TranslationPack* pack : packs) {
    InstallPack(pack, barrier);
  }
}

void BergamotTranslationProvider::InstallPack(
    const helium::TranslationPack* pack,
    InstallCallback callback) {
  if (installed_packs_.contains(pack)) {
    std::move(callback).Run(true);
    return;
  }

  auto update =
      base::BindOnce(&BergamotTranslationProvider::UpdatePack,
                     weak_ptr_factory_.GetWeakPtr(), pack, std::move(callback));
  if (std::ranges::contains(component_updater_->GetComponentIDs(),
                            GetComponentId(*pack))) {
    std::move(update).Run();
  } else {
    RegisterPack(pack, std::move(update));
  }
}

void BergamotTranslationProvider::UpdatePack(
    const helium::TranslationPack* pack,
    InstallCallback callback) {
  // Registering found the pack if it's on disk already.
  if (installed_packs_.contains(pack)) {
    std::move(callback).Run(true);
    return;
  }

  BergamotPackInstallerPolicy::UpdateOnDemand(
      component_updater_, *pack,
      base::BindOnce(&BergamotTranslationProvider::OnPackUpdated,
                     weak_ptr_factory_.GetWeakPtr(), pack,
                     std::move(callback)));
}

void BergamotTranslationProvider::OnPackUpdated(
    const helium::TranslationPack* pack,
    InstallCallback callback,
    bool success) {
  // The pack is ready by now if it was installed.
  std::move(callback).Run(success && installed_packs_.contains(pack));
}

void BergamotTranslationProvider::OnPackReady(
    const helium::TranslationPack* pack,
    const base::FilePath& install_dir) {
  // A pack that was removed while it was being updated stays removed.
  if (!IsAgreed(*pack)) {
    return;
  }

  installed_packs_[pack] = install_dir;

  // The service is launched again with the new pack when it's next needed.
  OnServiceDisconnected();
}

void BergamotTranslationProvider::ForgetPack(
    const helium::TranslationPack* pack) {
  installed_packs_.erase(pack);
  component_updater_->UnregisterComponent(GetComponentId(*pack));
  ScopedDictPrefUpdate(local_state_, prefs::kTranslationModelsLastUsed)
      ->Remove(GetPackKey(*pack));

  // The service is launched again without the pack when it's next needed.
  OnServiceDisconnected();
}

void BergamotTranslationProvider::LaunchService() {
  content::ServiceProcessHost::Launch(
      service_.BindNewPipeAndPassReceiver(),
      content::ServiceProcessHost::Options()
          .WithDisplayName("Helium Translation Service")
          .Pass());
  service_.set_disconnect_handler(
      base::BindOnce(&BergamotTranslationProvider::OnServiceDisconnected,
                     base::Unretained(this)));

  auto config = mojom::OnDeviceTranslationServiceConfig::New();
  std::vector<base::FilePath> package_paths;
  for (const auto& [pack, path] : installed_packs_) {
    config->packages.push_back(mojom::OnDeviceTranslationLanguagePackage::New(
        ToTranslateLanguage(pack->source_lang),
        ToTranslateLanguage(pack->target_lang)));
    package_paths.push_back(path);
  }

  // The proxy opens files from |package_paths| for the sandboxed service, on
  // a sequence that can block.
  scoped_refptr<base::SequencedTaskRunner> task_runner =
      base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE});
  task_runner->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](mojo::PendingReceiver<mojom::FileOperationProxy> receiver,
             scoped_refptr<base::SequencedTaskRunner> task_runner,
             std::vector<base::FilePath> package_paths) {
            mojo::MakeSelfOwnedReceiver(
                std::make_unique<FileOperationProxyImpl>(
                    std::move(task_runner), std::move(package_paths)),
                std::move(receiver));
          },
          config->file_operation_proxy.InitWithNewPipeAndPassReceiver(),
          task_runner, std::move(package_paths)));
  service_->SetServiceConfig(std::move(config));
}

void BergamotTranslationProvider::OnServiceDisconnected() {
  service_.reset();
  translators_.clear();
}

}  // namespace on_device_translation

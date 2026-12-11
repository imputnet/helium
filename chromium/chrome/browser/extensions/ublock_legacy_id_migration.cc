// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/extensions/ublock_legacy_id_migration.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/helium_services/extension_ids.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/browser_url_handler.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/api/storage/backend_task_runner.h"
#include "extensions/browser/api/storage/settings_namespace.h"
#include "extensions/browser/api/storage/storage_frontend.h"
#include "extensions/browser/api/storage/value_store_util.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/pref_names.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_id.h"
#include "extensions/common/manifest_handlers/web_accessible_resources_info.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "url/gurl.h"

namespace helium {

namespace {

using extensions::value_store_util::GetValueStoreDir;
using extensions::value_store_util::ModelType;

// Where CommandService keeps the extension that a keybinding belongs to.
constexpr char kCommandExtension[] = "extension";

// Where ExtensionPrefs keeps the location an extension was installed from.
constexpr char kExtensionLocation[] = "location";

// In uBlock Origin's extension prefs until its chrome.storage data has moved
// from the legacy id. It's saved along with the id change, so that a move that
// never ran or failed is retried on the next start.
constexpr char kLegacyStoragePending[] = "helium_legacy_storage_pending";

// Whether an extension other than the component that had the legacy id is
// installed under it, such as imputnet/ublock-origin-crx. The id's data is then
// that extension's.
bool IsLegacyIdTaken(const PrefService& prefs) {
  const base::DictValue* legacy =
      prefs.GetDict(extensions::pref_names::kExtensions)
          .FindDict(kUBlockOriginLegacyComponentId);
  return legacy &&
         legacy->FindInt(kExtensionLocation) !=
             static_cast<int>(extensions::mojom::ManifestLocation::kComponent);
}

// Replaces the legacy id in the pinned extensions. The default list has the
// new id already.
void MigratePinnedExtensions(PrefService& prefs) {
  const base::Value legacy(kUBlockOriginLegacyComponentId);
  if (!std::ranges::contains(
          prefs.GetList(extensions::pref_names::kPinnedExtensions), legacy)) {
    return;
  }

  ScopedListPrefUpdate update(&prefs,
                              extensions::pref_names::kPinnedExtensions);
  const base::Value id(kUBlockOriginComponentId);
  if (std::ranges::contains(*update, id)) {
    update->EraseValue(legacy);
  } else {
    *std::ranges::find(*update, legacy) = id.Clone();
  }
}

bool IsCommandOf(const base::Value& command, std::string_view extension_id) {
  const base::DictValue* dict = command.GetIfDict();
  const std::string* command_extension_id =
      dict ? dict->FindString(kCommandExtension) : nullptr;
  return command_extension_id && *command_extension_id == extension_id;
}

bool IsLegacyCommand(const base::Value& command) {
  return IsCommandOf(command, kUBlockOriginLegacyComponentId);
}

bool IsUBlockOriginCommand(const base::Value& command) {
  return IsLegacyCommand(command) ||
         IsCommandOf(command, kUBlockOriginComponentId);
}

// CommandService ends the keys of media keys with their extension id, as
// several extensions can share one.
std::string MigrateCommandKey(std::string_view key) {
  std::optional<std::string_view> media_key =
      base::RemoveSuffix(key, kUBlockOriginLegacyComponentId);
  return media_key ? base::StrCat({*media_key, kUBlockOriginComponentId})
                   : std::string(key);
}

// Moves keyboard shortcuts for uBlock Origin's commands to the new id. Like its
// other prefs, they replace those of a separately installed copy, so that each
// command keeps the one shortcut it had.
void MigrateCommands(PrefService& prefs) {
  if (std::ranges::none_of(
          prefs.GetDict(prefs::kExtensionCommands),
          [](const auto& entry) { return IsLegacyCommand(entry.second); })) {
    return;
  }

  ScopedDictPrefUpdate update(&prefs, prefs::kExtensionCommands);
  base::DictValue migrated;
  for (const auto [key, command] : *update) {
    if (IsLegacyCommand(command)) {
      migrated.Set(MigrateCommandKey(key),
                   command.GetDict().Clone().Set(kCommandExtension,
                                                 kUBlockOriginComponentId));
    }
  }
  update->EraseIf(
      [](const auto& entry) { return IsUBlockOriginCommand(entry.second); });
  update->Merge(std::move(migrated));
}

// Moves chrome.storage.local, which holds all of uBlock Origin's settings and
// filter lists, and chrome.storage.sync. Runs on the storage backend sequence,
// ahead of anything that could open them there. A legacy store replaces the one
// under the new id, which can only hold what uBlock Origin wrote after a move
// failed, or what a separately installed copy wrote before the component took
// over its id. Returns whether nothing is left to move.
bool MoveValueStores(const base::FilePath& profile_path) {
  bool moved = true;
  for (auto storage : {extensions::settings_namespace::LOCAL,
                       extensions::settings_namespace::SYNC}) {
    base::FilePath from = profile_path.Append(GetValueStoreDir(
        storage, ModelType::EXTENSION, kUBlockOriginLegacyComponentId));
    base::FilePath to = profile_path.Append(GetValueStoreDir(
        storage, ModelType::EXTENSION, kUBlockOriginComponentId));
    if (!base::PathExists(from)) {
      continue;
    }
    if (!base::DeletePathRecursively(to) || !base::Move(from, to)) {
      LOG(ERROR) << "Failed to move " << from << " to " << to;
      moved = false;
    }
  }
  return moved;
}

// Clears the web storage of an id's origin, which uBlock Origin only uses to
// cache chrome.storage.local and the filters it compiled from it. Keepalive
// loads waiting to retry are left alone, as they're cleared for all origins.
void ClearWebStorage(base::WeakPtr<Profile> profile,
                     const extensions::ExtensionId& extension_id) {
  if (!profile) {
    return;
  }

  profile->GetDefaultStoragePartition()->ClearDataForOrigin(
      ~(content::StoragePartition::REMOVE_DATA_MASK_SHADER_CACHE |
        content::StoragePartition::REMOVE_KEEPALIVE_LOADS_ATTEMPTING_RETRY),
      extensions::Extension::GetBaseURLFromExtensionId(extension_id),
      base::DoNothing());
}

// Clears what is left under the legacy id, as uninstalling would: its managed
// storage and its web storage.
void DeleteLegacyData(base::WeakPtr<Profile> profile) {
  if (!profile || IsLegacyIdTaken(*profile->GetPrefs())) {
    return;
  }

  if (auto* frontend = extensions::StorageFrontend::Get(profile.get())) {
    frontend->DeleteStorageSoon(kUBlockOriginLegacyComponentId,
                                base::DoNothing());
  }
  ClearWebStorage(profile, kUBlockOriginLegacyComponentId);
}

// Clears the legacy id once its stores moved. Otherwise, keeps its data and
// tries again on the next start.
void OnValueStoresMoved(base::WeakPtr<Profile> profile, bool moved) {
  if (!profile || !moved) {
    return;
  }

  extensions::ExtensionPrefs::Get(profile.get())
      ->UpdateExtensionPref(kUBlockOriginComponentId, kLegacyStoragePending,
                            std::nullopt);
  content::GetUIThreadTaskRunner({base::TaskPriority::BEST_EFFORT})
      ->PostTask(FROM_HERE, base::BindOnce(&DeleteLegacyData, profile));
}

// uBlock Origin reads its caches before chrome.storage, so the new id's web
// storage is cleared too, in case it cached what the moved stores replace. The
// clear runs once the profile has initialized, ahead of uBlock Origin starting,
// and its chrome.storage reads wait for the move on the same sequence.
void MoveLegacyStorage(Profile* profile) {
  content::GetUIThreadTaskRunner({})->PostTask(
      FROM_HERE, base::BindOnce(&ClearWebStorage, profile->GetWeakPtr(),
                                kUBlockOriginComponentId));
  extensions::GetBackendTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&MoveValueStores, profile->GetPath()),
      base::BindOnce(&OnValueStoresMoved, profile->GetWeakPtr()));
}

// Loads uBlock Origin's pages under the legacy id, such as bookmarks and
// restored tabs, from the new id, unless an extension with the legacy id is
// installed. Pages can open these URLs too, so only rewrite those that a page
// is never allowed to load, which it can't tell from a missing extension. In
// MV2, which uBlock Origin is, web accessible resources are open to all pages.
bool RewriteLegacyURL(GURL* url, content::BrowserContext* browser_context) {
  if (!url->SchemeIs(extensions::kExtensionScheme) ||
      url->host() != kUBlockOriginLegacyComponentId) {
    return false;
  }

  auto* registry = extensions::ExtensionRegistry::Get(browser_context);
  if (!registry ||
      registry->GetInstalledExtension(kUBlockOriginLegacyComponentId)) {
    return false;
  }

  const extensions::Extension* ublock =
      registry->enabled_extensions().GetByID(kUBlockOriginComponentId);
  if (!ublock ||
      extensions::WebAccessibleResourcesInfo::IsResourceWebAccessible(
          ublock, url->GetPath(), /*initiator_origin=*/nullptr)) {
    return false;
  }

  GURL::Replacements replacements;
  replacements.SetHostStr(kUBlockOriginComponentId);
  *url = url->ReplaceComponents(replacements);
  return true;
}

// Shows and saves the rewritten URL once it loads, so it's rewritten only once.
bool KeepRewrittenURL(GURL* url, content::BrowserContext* browser_context) {
  return true;
}

}  // namespace

void AddUBlockOriginLegacyURLHandler(content::BrowserURLHandler* handler) {
  handler->AddHandlerPair(&RewriteLegacyURL, &KeepRewrittenURL);
}

void MigrateUBlockOriginLegacyId(Profile* profile) {
  PrefService& prefs = *profile->GetPrefs();
  if (IsLegacyIdTaken(prefs)) {
    return;
  }

  // Pins and shortcuts can be saved apart from the extension prefs, so any left
  // under the legacy id are moved on each start.
  MigratePinnedExtensions(prefs);
  MigrateCommands(prefs);

  const base::DictValue& settings =
      prefs.GetDict(extensions::pref_names::kExtensions);
  const base::DictValue* ublock = settings.FindDict(kUBlockOriginComponentId);
  if (ublock && ublock->contains(kLegacyStoragePending)) {
    MoveLegacyStorage(profile);
    return;
  }

  if (!settings.FindDict(kUBlockOriginLegacyComponentId)) {
    return;
  }

  // The prefs carry over as they are: whether the user disabled uBlock Origin
  // or turned it off in incognito, and the browser prefs that it controls. Like
  // its stores, they replace those of a separately installed copy.
  {
    ScopedDictPrefUpdate update(&prefs, extensions::pref_names::kExtensions);
    std::optional<base::Value> legacy =
        update->Extract(kUBlockOriginLegacyComponentId);
    legacy->GetDict().Set(kLegacyStoragePending, true);
    update->Set(kUBlockOriginComponentId, std::move(*legacy));
  }
  MoveLegacyStorage(profile);
}

}  // namespace helium

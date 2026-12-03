// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_H_

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/accelerators/accelerator.h"

namespace base {
class DictValue;
}

class PrefService;

namespace browser_shortcuts {

struct ShortcutInfo {
  std::string serialized;
  std::u16string display_text;
  bool user_modifiable = true;
};

struct CommandInfo {
  int command_id = 0;
  std::u16string name;
  bool modified = false;
  std::vector<ShortcutInfo> accelerators;
};

enum class AssignmentResult {
  kSuccess,
  kInvalidAccelerator,
  kUnknownCommand,
  kShortcutLocked,
};

class BrowserShortcutService : public KeyedService {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnBrowserShortcutsChanged() = 0;
  };

  explicit BrowserShortcutService(PrefService* prefs);
  BrowserShortcutService(const BrowserShortcutService&) = delete;
  BrowserShortcutService& operator=(const BrowserShortcutService&) = delete;
  ~BrowserShortcutService() override;

  const std::vector<CommandInfo>& GetCommands() const;
  std::vector<std::pair<ui::Accelerator, int>> GetAcceleratorMap() const;
  bool HasCommand(int command_id) const;
  bool HasDefaultAccelerator(int command_id,
                             const ui::Accelerator& accelerator) const;

  AssignmentResult AssignAcceleratorToCommand(int command_id,
                                              const std::string& serialized);
  bool UnassignAcceleratorFromCommand(int command_id,
                                      const std::string& serialized);
  bool ResetAcceleratorsForCommand(int command_id);
  void ResetAccelerators();

  std::optional<int> FindCommandForAccelerator(
      const std::string& serialized) const;
  bool IsAcceleratorLocked(const std::string& serialized,
                           int command_id_to_ignore) const;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  struct AcceleratorEntry {
    ui::Accelerator accelerator;
    bool user_modifiable = true;

    bool operator==(const AcceleratorEntry&) const = default;
  };

 private:
  using CommandAccelerators = std::map<int, std::vector<AcceleratorEntry>>;
  struct AcceleratorDelta {
    std::vector<AcceleratorEntry> added;
    std::vector<AcceleratorEntry> removed;
  };
  using CommandAcceleratorDeltas = std::map<int, AcceleratorDelta>;

  void LoadFromPrefs();
  void PersistToPrefs(bool preserve_inactive_deltas = true);
  void RebuildCommandCache();
  void NotifyChanged();
  void OnCommandLabelsChanged();

  CommandAccelerators BuildCurrentDefaults() const;
  CommandAcceleratorDeltas ReadAcceleratorDeltasPref(
      bool* pref_needs_cleanup) const;
  std::vector<AcceleratorEntry> ReadAcceleratorDeltaList(
      const base::DictValue& pref,
      std::string_view key,
      bool* pref_needs_cleanup) const;
  AssignmentResult AssignAcceleratorToCommand(int command_id,
                                              AcceleratorEntry entry);
  bool UnassignAcceleratorFromCommand(int command_id,
                                      const ui::Accelerator& accelerator);
  std::optional<int> FindCommandForAccelerator(
      const ui::Accelerator& accelerator) const;
  bool IsAcceleratorLocked(const ui::Accelerator& accelerator,
                           int command_id_to_ignore) const;
  bool RemoveConflictingAccelerators(const ui::Accelerator& accelerator,
                                     int command_id_to_keep);
  std::vector<AcceleratorEntry>* FindMutableEntries(int command_id);
  bool HasDefaultEquivalent(int command_id) const;

  raw_ptr<PrefService> prefs_;
  PrefChangeRegistrar pref_change_registrar_;
  CommandAccelerators defaults_;
  CommandAccelerators current_;
  std::vector<CommandInfo> command_cache_;
  base::ObserverList<Observer> observers_;
};

}  // namespace browser_shortcuts

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERVICE_H_

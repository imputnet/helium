// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/helium_pins_list.h"

#include <algorithm>
#include <utility>

#include "base/uuid.h"

namespace helium_pins {

namespace {

// Keys of the pinned tabs preference entries. "url" is shared with
// PinnedTabCodec, which still reads the list to open pins at startup.
constexpr char kUrlKey[] = "url";
constexpr char kIdKey[] = "id";
constexpr char kSplitKey[] = "split";
constexpr char kSplitLayoutKey[] = "split_layout";
constexpr char kSplitRatioKey[] = "split_ratio";
constexpr char kStackedLayout[] = "stacked";
// Shared with PinnedTabCodec, which opens pins at startup in their container.
constexpr char kContainerIdKey[] = "container_id";

}  // namespace

std::string CreatePinId() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

PinList::PinList() = default;
PinList::PinList(const PinList&) = default;
PinList& PinList::operator=(const PinList&) = default;
PinList::PinList(PinList&&) = default;
PinList& PinList::operator=(PinList&&) = default;
PinList::~PinList() = default;

// static
PinList PinList::FromPref(const base::ListValue& value) {
  PinList list;
  for (const base::Value& entry : value) {
    const base::DictValue* const dict = entry.GetIfDict();
    const std::string* const url = dict ? dict->FindString(kUrlKey) : nullptr;
    if (!url) {
      continue;
    }

    const GURL pin_url(*url);
    if (!pin_url.is_valid()) {
      continue;
    }

    const std::string* const id = dict->FindString(kIdKey);
    if (id && !id->empty() && list.Find(*id) == list.end()) {
      list.pins_.push_back({*id, pin_url});
      if (const std::string* const container_id =
              dict->FindString(kContainerIdKey)) {
        list.pins_.back().container_id = *container_id;
      }

      if (const std::string* const split = dict->FindString(kSplitKey)) {
        Pin& pin = list.pins_.back();
        pin.split = *split;
        const std::string* const layout = dict->FindString(kSplitLayoutKey);
        pin.split_visual_data = split_tabs::SplitTabVisualData(
            layout && *layout == kStackedLayout
                ? split_tabs::SplitTabLayout::kStacked
                : split_tabs::SplitTabLayout::kSideBySide,
            dict->FindDouble(kSplitRatioKey).value_or(0.5));
      }

      continue;
    }

    // Lists written by PinnedTabCodec have no ids and repeat a URL for every
    // window that pinned it, so all windows' pins are merged into one set.
    if (!std::ranges::contains(list.pins_, pin_url, &Pin::url)) {
      const std::string new_id = CreatePinId();
      list.pins_.push_back({new_id, pin_url});
      list.migrated_ids_.insert(new_id);
    }
  }

  return list;
}

base::ListValue PinList::ToPref() const {
  base::ListValue value;
  for (const Pin& pin : pins_) {
    base::DictValue entry =
        base::DictValue().Set(kUrlKey, pin.url.spec()).Set(kIdKey, pin.id);
    if (!pin.container_id.empty()) {
      entry.Set(kContainerIdKey, pin.container_id);
    }

    if (!pin.split.empty()) {
      entry.Set(kSplitKey, pin.split);
      if (pin.split_visual_data.split_layout() ==
          split_tabs::SplitTabLayout::kStacked) {
        entry.Set(kSplitLayoutKey, kStackedLayout);
      }

      entry.Set(kSplitRatioKey, pin.split_visual_data.split_ratio());
    }

    value.Append(std::move(entry));
  }

  return value;
}

PinList::iterator PinList::Find(const std::string& id) {
  return std::ranges::find(pins_, id, &Pin::id);
}

PinList::iterator PinList::insert(const_iterator position, Pin pin) {
  return pins_.insert(position, std::move(pin));
}

PinList::iterator PinList::erase(const_iterator position) {
  return pins_.erase(position);
}

}  // namespace helium_pins

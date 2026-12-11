// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/container_tab_accent.h"

#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/containers/container_color.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/views/tabs/tab_style_views.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace {

constexpr float kActiveOutlineOpacity = 0.7f;
constexpr float kInactiveOutlineOpacity = 0.45f;

containers::ContainersService* GetContainersService(
    content::WebContents* contents) {
  if (!contents ||
      !base::FeatureList::IsEnabled(containers::features::kContainers)) {
    return nullptr;
  }
  return ContainersServiceFactory::GetForProfile(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
}

}  // namespace

ContainerTabAccent::ContainerTabAccent(base::RepeatingClosure on_changed)
    : on_changed_(std::move(on_changed)) {}

ContainerTabAccent::~ContainerTabAccent() = default;

void ContainerTabAccent::Update(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  containers::ContainersService* service = GetContainersService(contents);

  std::string container_id =
      service ? containers::GetContainerIdForWebContents(contents)
              : std::string();

  // Only tabs in a container follow edits to the containers.
  if (container_id.empty()) {
    service_observation_.Reset();
  } else if (!service_observation_.IsObservingSource(service)) {
    service_observation_.Reset();
    service_observation_.Observe(service);
  }

  if (container_id == container_id_) {
    return;
  }

  container_id_ = std::move(container_id);
  ReadContainer();
}

void ContainerTabAccent::StopObserving() {
  service_observation_.Reset();
}

void ContainerTabAccent::Paint(gfx::Canvas* canvas,
                               const views::View& tab,
                               const TabStyleViews& tab_style,
                               bool is_active) const {
  if (!color_) {
    return;
  }

  gfx::ScopedCanvas scoped_canvas(canvas);
  const SkPath path = tab_style.GetPath(TabStyle::PathType::kHighlight,
                                        canvas->image_scale(), {});
  const float scale = canvas->UndoDeviceScaleFactor();

  // Only the inner half of the stroke is inside the clip, which leaves a 1dp
  // outline flush with the inside of the tab's shape.
  canvas->ClipPath(path, true);

  // The same color as a tab group's, which depends on the theme and frame.
  const bool frame_active =
      tab.GetWidget() && tab.GetWidget()->ShouldPaintAsActive();
  SkColor4f color = SkColor4f::FromColor(tab.GetColorProvider()->GetColor(
      GetTabGroupTabStripColorId(*color_, frame_active)));
  color.fA = is_active ? kActiveOutlineOpacity : kInactiveOutlineOpacity;

  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(2 * scale);
  flags.setColor(color);

  canvas->DrawPath(path, flags);
}

void ContainerTabAccent::ReadContainer() {
  containers::mojom::ContainerPtr container;
  if (!container_id_.empty()) {
    container = service_observation_.GetSource()->GetRuntimeContainerById(
        container_id_);
  }

  std::u16string name =
      container ? base::UTF8ToUTF16(container->name) : std::u16string();
  std::optional<tab_groups::TabGroupColorId> color =
      container ? std::optional(containers::GetContainerColorId(
                      container->background_color))
                : std::nullopt;

  if (name == name_ && color == color_) {
    return;
  }

  name_ = std::move(name);
  color_ = color;
  on_changed_.Run();
}

void ContainerTabAccent::OnContainersListChanged() {
  ReadContainer();
}

std::u16string AddContainerToAccessibleTabLabel(const tabs::TabInterface* tab,
                                                const std::u16string& label) {
  content::WebContents* contents = tab->GetContents();
  containers::ContainersService* service = GetContainersService(contents);
  if (!service) {
    return label;
  }

  const std::string container_id =
      containers::GetContainerIdForWebContents(contents);
  if (container_id.empty()) {
    return label;
  }

  containers::mojom::ContainerPtr container =
      service->GetRuntimeContainerById(container_id);
  if (!container) {
    return label;
  }

  return l10n_util::GetStringFUTF16(IDS_TAB_AX_LABEL_CONTAINER_FORMAT, label,
                                    base::UTF8ToUTF16(container->name));
}

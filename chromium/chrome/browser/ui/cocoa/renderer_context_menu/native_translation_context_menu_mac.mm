// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/cocoa/renderer_context_menu/native_translation_context_menu_mac.h"

#import <Cocoa/Cocoa.h>
#include <objc/message.h>

#include "base/apple/foundation_util.h"
#include "base/strings/sys_string_conversions.h"
#import "chrome/browser/ui/cocoa/renderer_context_menu/helium_translate_popover.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "third_party/blink/public/common/context_menu_data/edit_flags.h"
#include "third_party/blink/public/mojom/forms/form_control_type.mojom.h"
#import "ui/base/cocoa/base_view.h"
#include "ui/gfx/geometry/rect.h"

namespace native_translation_context_menu {
namespace {

using blink::ContextMenuDataEditFlags;

constexpr CGFloat kSystemTranslateAnchorSize = 1;
constexpr CGFloat kMaxSystemTranslateAnchorSelectionVisibleRatio = 0.8;

struct SystemTranslatePopoverAnchor {
  NSRect rect;
  NSRectEdge preferred_edge;
};

SEL IsAvailableSelector() {
  // Avoid @selector() for private TranslationUI selectors so the code has no
  // compile-time dependency on private SDK declarations.
  static SEL selector = NSSelectorFromString(@"isAvailable");
  return selector;
}

SEL SetTextSelector() {
  static SEL selector = NSSelectorFromString(@"setText:");
  return selector;
}

SEL SetSourceViewSelector() {
  static SEL selector = NSSelectorFromString(@"setSourceView:");
  return selector;
}

SEL SetIsSourceEditableSelector() {
  static SEL selector = NSSelectorFromString(@"setIsSourceEditable:");
  return selector;
}

Class SystemTranslationViewControllerClass() {
  static Class controller_class = []() -> Class {
    // TranslationUI is private API. Load it at runtime and validate selectors
    // so missing or changed OS support only disables this menu item.
    NSBundle* bundle = [NSBundle
        bundleWithPath:@"/System/Library/PrivateFrameworks/TranslationUI.framework"];
    if (!bundle) {
      return Nil;
    }
    if (![bundle load]) {
      return Nil;
    }
    return NSClassFromString(@"LTUITranslationViewController");
  }();
  return controller_class;
}

bool IsSystemTranslateControllerUsable(Class controller_class) {
  // Treat any private API shape change as unavailable before sending messages
  // that would otherwise crash on an unrecognized selector.
  return controller_class &&
         [controller_class respondsToSelector:IsAvailableSelector()] &&
         [controller_class instancesRespondToSelector:SetTextSelector()] &&
         [controller_class
             instancesRespondToSelector:SetSourceViewSelector()] &&
         [controller_class
             instancesRespondToSelector:SetIsSourceEditableSelector()];
}

bool IsSystemTranslateAvailable() {
  Class controller_class = SystemTranslationViewControllerClass();
  if (!IsSystemTranslateControllerUsable(controller_class)) {
    return false;
  }

  return reinterpret_cast<BOOL (*)(Class, SEL)>(objc_msgSend)(
      controller_class, IsAvailableSelector());
}

NSRect PointAnchorRect(NSPoint point) {
  return NSMakeRect(point.x - kSystemTranslateAnchorSize / 2,
                    point.y - kSystemTranslateAnchorSize / 2,
                    kSystemTranslateAnchorSize, kSystemTranslateAnchorSize);
}

bool ShouldCenterSystemTranslateAnchor(NSRect selection_rect,
                                       NSRect visible_rect) {
  // Very large selections make a side anchor misleading and can leave little
  // useful space around the selection. Anchor to the visible page area instead.
  return NSIsEmptyRect(selection_rect) || NSIsEmptyRect(visible_rect) ||
         NSWidth(selection_rect) >=
             NSWidth(visible_rect) *
                 kMaxSystemTranslateAnchorSelectionVisibleRatio ||
         NSHeight(selection_rect) >=
             NSHeight(visible_rect) *
                 kMaxSystemTranslateAnchorSelectionVisibleRatio;
}

bool CanFitSystemTranslatePopover(CGFloat space, CGFloat content_length) {
  // A zero fitting size means the private view has not reported a useful size.
  // Treat that as fitting so the fallback is not chosen unnecessarily.
  return content_length <= 0 || space >= content_length;
}

bool CanShowForParams(const content::ContextMenuParams& params) {
  return params.form_control_type !=
             blink::mojom::FormControlType::kInputPassword &&
         !params.selection_text.empty() && params.link_url.is_empty() &&
         (params.edit_flags & ContextMenuDataEditFlags::kCanTranslate) != 0;
}

SystemTranslatePopoverAnchor SystemTranslateAnchorForSelection(
    const gfx::Rect& selection_rect,
    BaseView* view,
    NSSize content_size) {
  NSRect visible_rect = NSIntersectionRect(view.visibleRect, view.bounds);
  if (NSIsEmptyRect(visible_rect)) {
    return {NSZeroRect, NSMaxYEdge};
  }

  NSRect selection_ns_rect = selection_rect.IsEmpty()
                                 ? NSZeroRect
                                 : [view flipRectToNSRect:selection_rect];
  selection_ns_rect = NSIntersectionRect(selection_ns_rect, visible_rect);
  if (ShouldCenterSystemTranslateAnchor(selection_ns_rect, visible_rect)) {
    return {visible_rect, NSMaxYEdge};
  }

  CGFloat left_space = NSMinX(selection_ns_rect) - NSMinX(visible_rect);
  CGFloat right_space = NSMaxX(visible_rect) - NSMaxX(selection_ns_rect);
  CGFloat top_space = NSMaxY(visible_rect) - NSMaxY(selection_ns_rect);
  CGFloat bottom_space = NSMinY(selection_ns_rect) - NSMinY(visible_rect);
  CGFloat anchor_y = NSMidY(selection_ns_rect);

  CGFloat best_space = -1;
  NSPoint anchor_point = NSZeroPoint;
  NSRectEdge preferred_edge = NSMaxYEdge;
  // Prefer an edge where the popover's reported fitting size can fit. If
  // several edges fit, use the one with the most available space.
  if (CanFitSystemTranslatePopover(right_space, content_size.width)) {
    best_space = right_space;
    anchor_point = NSMakePoint(NSMaxX(selection_ns_rect), anchor_y);
    preferred_edge = NSMaxXEdge;
  }
  if (CanFitSystemTranslatePopover(left_space, content_size.width) &&
      left_space > best_space) {
    best_space = left_space;
    anchor_point = NSMakePoint(NSMinX(selection_ns_rect), anchor_y);
    preferred_edge = NSMinXEdge;
  }
  if (CanFitSystemTranslatePopover(top_space, content_size.height) &&
      top_space > best_space) {
    best_space = top_space;
    anchor_point =
        NSMakePoint(NSMidX(selection_ns_rect), NSMaxY(selection_ns_rect));
    preferred_edge = NSMaxYEdge;
  }
  if (CanFitSystemTranslatePopover(bottom_space, content_size.height) &&
      bottom_space > best_space) {
    best_space = bottom_space;
    anchor_point =
        NSMakePoint(NSMidX(selection_ns_rect), NSMinY(selection_ns_rect));
    preferred_edge = NSMinYEdge;
  }
  if (best_space < 0) {
    return {visible_rect, NSMaxYEdge};
  }

  return {PointAnchorRect(anchor_point), preferred_edge};
}

BaseView* SourceViewForRenderFrameHost(
    content::RenderFrameHost* render_frame_host) {
  // The TranslationUI controller needs the AppKit view that owns the selected
  // text. Resolve it from the local frame's RenderWidgetHost, not the tab view.
  if (!render_frame_host || !render_frame_host->GetRenderWidgetHost()) {
    return nil;
  }

  content::RenderWidgetHostView* view =
      render_frame_host->GetRenderWidgetHost()->GetView();
  if (!view) {
    return nil;
  }

  NSView* native_view = view->GetNativeView().GetNativeNSView();
  if (!native_view || !native_view.window) {
    return nil;
  }

  return base::apple::ObjCCast<BaseView>(native_view);
}

}  // namespace

bool IsAvailable() {
  return IsSystemTranslateAvailable();
}

bool CanShow(content::RenderFrameHost* render_frame_host,
             const content::ContextMenuParams& params) {
  // Browser-level policy, URL, MIME type, and NTP checks live in
  // RenderViewContextMenuMac. This helper only gates native UI prerequisites.
  return CanShowForParams(params) && IsAvailable() &&
         SourceViewForRenderFrameHost(render_frame_host);
}

void Show(content::RenderFrameHost* render_frame_host,
          const content::ContextMenuParams& params) {
  if (!CanShowForParams(params) || !IsAvailable()) {
    return;
  }

  BaseView* source_view = SourceViewForRenderFrameHost(render_frame_host);
  if (!source_view) {
    return;
  }

  NSViewController* controller =
      base::apple::ObjCCast<NSViewController>(
          [[SystemTranslationViewControllerClass() alloc] initWithNibName:nil
                                                                   bundle:nil]);
  if (!controller) {
    return;
  }

  NSAttributedString* selection_text = [[NSAttributedString alloc]
      initWithString:base::SysUTF16ToNSString(params.selection_text)];
  // LTUITranslationViewController is private API, so these setters are called
  // dynamically instead of through SDK declarations. objc_msgSend must be cast
  // to each selector's exact signature. Using an untyped call can use the wrong
  // calling convention on some architectures.
  reinterpret_cast<void (*)(id, SEL, NSAttributedString*)>(objc_msgSend)(
      controller, SetTextSelector(), selection_text);
  reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend)(
      controller, SetSourceViewSelector(), source_view);
  reinterpret_cast<void (*)(id, SEL, BOOL)>(objc_msgSend)(
      controller, SetIsSourceEditableSelector(), NO);

  NSPopover* popover = [[NSPopover alloc] init];
  popover.behavior = NSPopoverBehaviorTransient;
  popover.contentViewController = controller;

  // Compute the anchor after assigning the controller so the private view can
  // load and report a fitting size.
  SystemTranslatePopoverAnchor anchor = SystemTranslateAnchorForSelection(
      params.selection_rect, source_view, controller.view.fittingSize);
  if (NSIsEmptyRect(anchor.rect)) {
    return;
  }

  [HeliumTranslatePopover closeActivePopovers];
  HeliumTranslatePopover* popover_controller =
      [[HeliumTranslatePopover alloc] initWithPopover:popover
                                           sourceView:source_view];
  [popover_controller showRelativeToRect:anchor.rect
                           preferredEdge:anchor.preferred_edge];
}

}  // namespace native_translation_context_menu

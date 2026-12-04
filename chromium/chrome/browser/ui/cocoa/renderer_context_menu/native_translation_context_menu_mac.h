// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_NATIVE_TRANSLATION_CONTEXT_MENU_MAC_H_
#define CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_NATIVE_TRANSLATION_CONTEXT_MENU_MAC_H_

namespace content {
struct ContextMenuParams;
class RenderFrameHost;
}  // namespace content

namespace native_translation_context_menu {

bool IsAvailable();

bool CanShow(content::RenderFrameHost* render_frame_host,
             const content::ContextMenuParams& params);

void Show(content::RenderFrameHost* render_frame_host,
          const content::ContextMenuParams& params);

}  // namespace native_translation_context_menu

#endif  // CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_NATIVE_TRANSLATION_CONTEXT_MENU_MAC_H_

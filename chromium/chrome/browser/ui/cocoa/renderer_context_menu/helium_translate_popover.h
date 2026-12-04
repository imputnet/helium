// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_HELIUM_TRANSLATE_POPOVER_H_
#define CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_HELIUM_TRANSLATE_POPOVER_H_

#import <Cocoa/Cocoa.h>

// Owns the lifetime of a single native translation NSPopover, including the
// AppKit observers that dismiss it when the user scrolls over the source view
// or the source window closes. The controller keeps itself alive (NSPopover's
// delegate is a weak reference) until the popover closes, so callers do not
// need to retain it.
@interface HeliumTranslatePopover : NSObject <NSPopoverDelegate>

// Closes any translation popover that is currently visible. Keeps at most one
// popover alive so repeated context menu actions do not stack popovers.
+ (void)closeActivePopovers;

- (instancetype)initWithPopover:(NSPopover*)popover
                     sourceView:(NSView*)sourceView NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

// Shows the popover relative to |rect| within the source view, taking over the
// popover's lifetime.
- (void)showRelativeToRect:(NSRect)rect
             preferredEdge:(NSRectEdge)preferredEdge;

@end

#endif  // CHROME_BROWSER_UI_COCOA_RENDERER_CONTEXT_MENU_HELIUM_TRANSLATE_POPOVER_H_

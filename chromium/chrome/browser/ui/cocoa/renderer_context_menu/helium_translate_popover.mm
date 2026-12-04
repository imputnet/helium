// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#import "chrome/browser/ui/cocoa/renderer_context_menu/helium_translate_popover.h"

namespace {

// Strongly holds every visible controller so it stays alive until its popover
// closes. NSPopover.delegate is a weak reference, so without this the controller
// could be deallocated while its event monitors are still installed.
NSMutableSet<HeliumTranslatePopover*>* ActiveTranslatePopovers() {
  static NSMutableSet<HeliumTranslatePopover*>* controllers =
      [[NSMutableSet alloc] init];
  return controllers;
}

}  // namespace

@interface HeliumTranslatePopover ()
- (void)close;
- (void)installEventMonitors;
- (void)tearDown;
- (void)closeForScrollEvent:(NSEvent*)event inWindow:(NSWindow*)window;
@end

@implementation HeliumTranslatePopover {
  NSPopover* _popover;
  NSView* _sourceView;
  id _scrollMonitor;
  id _windowCloseObserver;
}

+ (void)closeActivePopovers {
  for (HeliumTranslatePopover* controller in
       [ActiveTranslatePopovers() allObjects]) {
    [controller close];
  }
}

- (instancetype)initWithPopover:(NSPopover*)popover
                     sourceView:(NSView*)sourceView {
  if ((self = [super init])) {
    _popover = popover;
    _sourceView = sourceView;
    _popover.delegate = self;
  }
  return self;
}

- (void)showRelativeToRect:(NSRect)rect
             preferredEdge:(NSRectEdge)preferredEdge {
  [ActiveTranslatePopovers() addObject:self];
  [_popover showRelativeToRect:rect
                        ofView:_sourceView
                 preferredEdge:preferredEdge];
  if (![_popover isShown]) {
    [self tearDown];
    return;
  }
  [self installEventMonitors];
}

- (void)close {
  [_popover close];
  if (![_popover isShown]) {
    [self tearDown];
  }
}

- (void)installEventMonitors {
  NSWindow* sourceWindow = _sourceView.window;
  __weak HeliumTranslatePopover* weakSelf = self;

  // Transient popovers close for many normal AppKit interactions, but scrolling
  // inside the web contents does not necessarily dismiss this private view.
  _scrollMonitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel
                                   handler:^NSEvent*(NSEvent* event) {
                                     [weakSelf closeForScrollEvent:event
                                                          inWindow:sourceWindow];
                                     return event;
                                   }];

  _windowCloseObserver = [[NSNotificationCenter defaultCenter]
      addObserverForName:NSWindowWillCloseNotification
                  object:sourceWindow
                   queue:nil
              usingBlock:^(NSNotification*) {
                [weakSelf close];
              }];
}

- (void)closeForScrollEvent:(NSEvent*)event inWindow:(NSWindow*)window {
  if (event.window != window) {
    return;
  }
  NSPoint location = [_sourceView convertPoint:event.locationInWindow
                                      fromView:nil];
  if ([_sourceView mouse:location inRect:_sourceView.bounds]) {
    [self close];
  }
}

- (void)tearDown {
  if (_scrollMonitor) {
    [NSEvent removeMonitor:_scrollMonitor];
    _scrollMonitor = nil;
  }
  if (_windowCloseObserver) {
    [[NSNotificationCenter defaultCenter] removeObserver:_windowCloseObserver];
    _windowCloseObserver = nil;
  }
  _popover.delegate = nil;
  // Drops the controller's last strong reference; safe to call mid-callback
  // because ARC keeps |self| alive for the duration of this method.
  [ActiveTranslatePopovers() removeObject:self];
}

// NSPopoverDelegate:
- (void)popoverDidClose:(NSNotification*)notification {
  [self tearDown];
}

@end

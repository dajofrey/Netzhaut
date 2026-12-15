#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Carbon/Carbon.h>

#include "Window.h"
#include "WindowPrivate.h"

#include "../../Window/Window.h"
#include "../../Window/WindowSettings.h"
#include "../../Window/Listener.h"
#include "../../Window/Event.h"
#include "../../../nh-api/nh-wsi.h"
#include "../../Common/Config.h"

#include "../../Common/Includes.h"
#include "../../Common/Log.h"

// Private Objective-C interfaces and implementations

@interface CustomView : NSView
@property (nonatomic, assign) void *Window_p;
@end

@implementation CustomView

- (BOOL)isOpaque {
    return YES;
}

// Tell AppKit: yes, I want key events
- (BOOL)acceptsFirstResponder {
    return YES;
}

- (BOOL)becomeFirstResponder {
    return YES;
}

- (BOOL)resignFirstResponder {
    return YES;
}

- (void)rightMouseDown:(NSEvent *)event
{
    // Convert from window coordinates into this view's local coordinates
    NSPoint winPoint   = [event locationInWindow];
    NSPoint localPoint = [self convertPoint:winPoint fromView:nil];

    // Flip Y if your C API expects origin at bottom-left
    localPoint.y = self.bounds.size.height - localPoint.y;

    // Use the window's backingScaleFactor for Retina support
    CGFloat scale = self.window.backingScaleFactor;
    int px = (int)lround(localPoint.x * scale);
    int py = (int)lround(localPoint.y * scale);

    // Use the pointer you injected into the view
    nh_wsi_sendMouseEvent(self.Window_p, px, py,
                          NH_API_TRIGGER_PRESS, NH_API_MOUSE_RIGHT);
}

- (void)rightMouseUp:(NSEvent *)event
{
    // Convert from window coordinates into this view's local coordinates
    NSPoint winPoint   = [event locationInWindow];
    NSPoint localPoint = [self convertPoint:winPoint fromView:nil];

    // Flip Y if your API expects origin at bottom-left
    localPoint.y = self.bounds.size.height - localPoint.y;

    // Use the window's backingScaleFactor for Retina displays
    CGFloat scale = self.window.backingScaleFactor;
    int px = (int)lround(localPoint.x * scale);
    int py = (int)lround(localPoint.y * scale);

    // Send mouse release event to your API
    nh_wsi_sendMouseEvent(self.Window_p, px, py,
                          NH_API_TRIGGER_RELEASE,
                          NH_API_MOUSE_RIGHT);
}

@end

@implementation CustomWindowDelegate

- (instancetype)initWithWindow:(nh_wsi_Window *)window
{
    self = [super init];
    if (self != nil) {
        Window_p = window;
    }
    return self;
}

- (void)windowDidResize:(NSNotification *)notification
{
    if (!Window_p) return;

    NSWindow *window = [notification object];
    NSView *view = [window contentView];

    NSRect bounds = view.bounds; // in points
    CGFloat scale = [window backingScaleFactor];

    int pointWidth  = (int)bounds.size.width;
    int pointHeight = (int)bounds.size.height;
    int pixelWidth  = (int)lround(bounds.size.width  * scale);
    int pixelHeight = (int)lround(bounds.size.height * scale);

    // Optional: window position in screen coordinates
    NSRect screenFrame = [window frame];

    nh_wsi_sendWindowEvent(Window_p,
        NH_API_WINDOW_CONFIGURE,
        (int)screenFrame.origin.x, (int)screenFrame.origin.y,
        pointWidth, pointHeight,
        pixelWidth, pixelHeight);
}

- (void)windowDidMove:(NSNotification *)notification
{
    if (!Window_p) return;
    
    NSWindow *window = [notification object];

    NSRect contentRect = [window contentRectForFrameRect:[window frame]];
    NSView *view = [window contentView];
    CGFloat scale = [window backingScaleFactor];

    int pointWidth  = (int)contentRect.size.width;
    int pointHeight = (int)contentRect.size.height;

    int pixelWidth  = (int)(contentRect.size.width  * scale);
    int pixelHeight = (int)(contentRect.size.height * scale);

    nh_wsi_sendWindowEvent(Window_p, NH_API_WINDOW_CONFIGURE, 
        contentRect.origin.x, contentRect.origin.y, 
        pointWidth, pointHeight,
        pixelWidth, pixelHeight);
}

- (void)windowDidBecomeKey:(NSNotification *)notification
{
//    if (!Window_p) return;
//    nh_wsi_sendWindowEvent(Window_p, NH_API_WINDOW_FOCUS_IN, 0, 0, 0, 0, 0, 0);
}

- (void)windowDidResignKey:(NSNotification *)notification
{
//    if (!Window_p) return;
//    nh_wsi_sendWindowEvent(Window_p, NH_API_WINDOW_FOCUS_OUT, 0, 0, 0, 0, 0, 0);
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    if (!Window_p) return NO;
    // TODO: Send close event instead of exiting
    exit(0);
    return NO;
}

@end

@implementation CustomWindow

- (instancetype)initWithWindow:(nh_wsi_Window *)window 
                  contentRect:(NSRect)contentRect
                  styleMask:(NSWindowStyleMask)style
                  backing:(NSBackingStoreType)backingStoreType
                  defer:(BOOL)flag
{
    self = [super initWithContentRect:contentRect
                           styleMask:style
                             backing:backingStoreType
                               defer:flag];
    if (self != nil) {
        Window_p = window;
        self.opaque = YES;
        self.backgroundColor = [NSColor blackColor];
        self.hasShadow = YES;
    }
    return self;
}

- (BOOL)isOpaque {
    return YES;
}

- (void)mouseDown:(NSEvent *)event
{
    NSPoint winPoint   = [event locationInWindow];
    NSPoint localPoint = [self.contentView convertPoint:winPoint fromView:nil];
    localPoint.y = self.contentView.bounds.size.height - localPoint.y;
    CGFloat scale = self.backingScaleFactor;
    int px = (int)lround(localPoint.x * scale);
    int py = (int)lround(localPoint.y * scale);
    nh_wsi_sendMouseEvent(Window_p, px, py, NH_API_TRIGGER_PRESS, NH_API_MOUSE_LEFT);
}

- (void)mouseUp:(NSEvent *)event
{
    NSPoint winPoint   = [event locationInWindow];
    NSPoint localPoint = [self.contentView convertPoint:winPoint fromView:nil];
    localPoint.y = self.contentView.bounds.size.height - localPoint.y;
    CGFloat scale = self.backingScaleFactor;
    int px = (int)lround(localPoint.x * scale);
    int py = (int)lround(localPoint.y * scale);
    nh_wsi_sendMouseEvent(Window_p, px, py, NH_API_TRIGGER_RELEASE, NH_API_MOUSE_LEFT);
}

- (void)mouseMoved:(NSEvent *)event
{
    NSPoint winPoint   = [event locationInWindow];
    NSPoint localPoint = [self.contentView convertPoint:winPoint fromView:nil];
    localPoint.y = self.contentView.bounds.size.height - localPoint.y;
    CGFloat scale = self.backingScaleFactor;
    int px = (int)lround(localPoint.x * scale);
    int py = (int)lround(localPoint.y * scale);
    nh_wsi_sendMouseEvent(Window_p, px, py, NH_API_TRIGGER_MOVE, NH_API_MOUSE_MOVE);
}

- (void)mouseDragged:(NSEvent *)event
{
    NSPoint point = [self.contentView convertPoint:event.locationInWindow fromView:nil];
    point.y = self.contentView.bounds.size.height - point.y;
    CGFloat scale = self.backingScaleFactor;
    nh_wsi_sendMouseEvent(Window_p, (int)lround(point.x * scale),
                          (int)lround(point.y * scale), NH_API_TRIGGER_MOVE, NH_API_MOUSE_LEFT);
}

- (void)rightMouseDragged:(NSEvent *)event
{
    NSPoint point = [self convertPointFromScreen:[event locationInWindow]];
    nh_wsi_sendMouseEvent(Window_p, point.x, point.y, NH_API_TRIGGER_MOVE, NH_API_MOUSE_RIGHT);
}

- (void)otherMouseDown:(NSEvent *)event
{
    NSPoint point = [self convertPointFromScreen:[event locationInWindow]];
    nh_wsi_sendMouseEvent(Window_p, point.x, point.y, NH_API_TRIGGER_PRESS, NH_API_MOUSE_MIDDLE);
}

- (void)otherMouseUp:(NSEvent *)event
{
    NSPoint point = [self convertPointFromScreen:[event locationInWindow]];
    nh_wsi_sendMouseEvent(Window_p, point.x, point.y, NH_API_TRIGGER_RELEASE, NH_API_MOUSE_MIDDLE);
}

- (void)otherMouseDragged:(NSEvent *)event
{
    NSPoint point = [self convertPointFromScreen:[event locationInWindow]];
    nh_wsi_sendMouseEvent(Window_p, point.x, point.y, NH_API_TRIGGER_MOVE, NH_API_MOUSE_MIDDLE);
}

- (void)scrollWheel:(NSEvent *)event
{
    NSPoint point = [self.contentView convertPoint:event.locationInWindow fromView:nil];
    point.y = self.contentView.bounds.size.height - point.y;
    CGFloat scale = self.backingScaleFactor;
    int px = (int)lround(point.x * scale);
    int py = (int)lround(point.y * scale);

    if (event.phase & NSEventPhaseBegan)
        nh_wsi_sendScrollGestureEvent(Window_p, NH_API_TRIGGER_PRESS,
            NH_API_GESTURE_SOURCE_SCROLL, px, py);
    if (event.momentumPhase & NSEventPhaseBegan)
        nh_wsi_sendScrollGestureEvent(Window_p, NH_API_TRIGGER_PRESS,
            NH_API_GESTURE_SOURCE_SCROLL_MOMENTUM, px, py);

    // Use precise deltas if available (trackpad / Magic Mouse)
    CGFloat dy = event.hasPreciseScrollingDeltas ? event.scrollingDeltaY : event.deltaY;
    CGFloat dx = event.hasPreciseScrollingDeltas ? event.scrollingDeltaX : event.deltaX;

    if (dx > 0 && (dx >= 0 ? dx : -dx) > (dy >= 0 ? dy : -dy)) {
        nh_wsi_sendMouseEvent(Window_p, px, py,
                              NH_API_TRIGGER_RIGHT, NH_API_MOUSE_SCROLL);
    } else if (dx < 0 && (dx >= 0 ? dx : -dx) > (dy >= 0 ? dy : -dy)) {
        nh_wsi_sendMouseEvent(Window_p, px, py,
                              NH_API_TRIGGER_LEFT, NH_API_MOUSE_SCROLL);
    } else if (dy > 0) {
        nh_wsi_sendMouseEvent(Window_p, px, py,
                              NH_API_TRIGGER_UP, NH_API_MOUSE_SCROLL);
    } else if (dy < 0) {
        nh_wsi_sendMouseEvent(Window_p, px, py,
                              NH_API_TRIGGER_DOWN, NH_API_MOUSE_SCROLL);
    }
    if (event.phase & (NSEventPhaseEnded | NSEventPhaseCancelled))
        nh_wsi_sendScrollGestureEvent(Window_p,
            event.phase & NSEventPhaseCancelled ? NH_API_TRIGGER_CANCEL : NH_API_TRIGGER_RELEASE,
            NH_API_GESTURE_SOURCE_SCROLL, px, py);
    if (event.momentumPhase & (NSEventPhaseEnded | NSEventPhaseCancelled))
        nh_wsi_sendScrollGestureEvent(Window_p,
            event.momentumPhase & NSEventPhaseCancelled ? NH_API_TRIGGER_CANCEL : NH_API_TRIGGER_RELEASE,
            NH_API_GESTURE_SOURCE_SCROLL_MOMENTUM, px, py);
}

- (void)keyDown:(NSEvent *)event
{
    NH_ENCODING_UTF32 codepoint = 0;
 
    if (event.characters.length > 0) {
        codepoint = [event.characters characterAtIndex:0];
    }

    NH_API_TRIGGER_E trigger = NH_API_TRIGGER_PRESS;
    NH_API_MODIFIER_FLAG state = 0;
    NH_API_KEY_E special = 0;
   
    if (event.modifierFlags & NSEventModifierFlagShift) state |= NH_API_MODIFIER_SHIFT;
    if (event.modifierFlags & NSEventModifierFlagControl) state |= NH_API_MODIFIER_CONTROL;
    if (event.modifierFlags & NSEventModifierFlagOption) state |= NH_API_MODIFIER_MOD1;
    if (event.modifierFlags & NSEventModifierFlagCommand) state |= NH_API_MODIFIER_MOD4;

    switch ([event keyCode]) {
        case kVK_LeftArrow:  special = NH_API_KEY_KP_LEFT;  break;
        case kVK_UpArrow:    special = NH_API_KEY_KP_UP;    break;
        case kVK_RightArrow: special = NH_API_KEY_KP_RIGHT; break;
        case kVK_DownArrow:  special = NH_API_KEY_KP_DOWN;  break;
    }

    if (special) {codepoint = 0;}

    nh_wsi_sendKeyboardEvent(Window_p, codepoint, special, trigger, state);
}

- (void)keyUp:(NSEvent *)event
{
    NH_ENCODING_UTF32 codepoint = 0;

    if (event.characters.length > 0) {
        codepoint = [event.characters characterAtIndex:0];
    }

    NH_API_TRIGGER_E trigger = NH_API_TRIGGER_RELEASE;
    NH_API_MODIFIER_FLAG state = 0;
    NH_API_KEY_E special = 0;
   
    if (event.modifierFlags & NSEventModifierFlagShift) state |= NH_API_MODIFIER_SHIFT;
    if (event.modifierFlags & NSEventModifierFlagControl) state |= NH_API_MODIFIER_CONTROL;
    if (event.modifierFlags & NSEventModifierFlagOption) state |= NH_API_MODIFIER_MOD1;
    if (event.modifierFlags & NSEventModifierFlagCommand) state |= NH_API_MODIFIER_MOD4;

    switch ([event keyCode]) {
        case kVK_LeftArrow:  special = NH_API_KEY_KP_LEFT;  break;
        case kVK_UpArrow:    special = NH_API_KEY_KP_UP;    break;
        case kVK_RightArrow: special = NH_API_KEY_KP_RIGHT; break;
        case kVK_DownArrow:  special = NH_API_KEY_KP_DOWN;  break;
    }

    if (special) {codepoint = 0;}

    nh_wsi_sendKeyboardEvent(Window_p, codepoint, special, trigger, state);
}

- (void)flagsChanged:(NSEvent *)event
{
    NH_ENCODING_UTF32 codepoint = 0;
    NH_API_MODIFIER_FLAG state = 0;
    
    if (event.modifierFlags & NSEventModifierFlagShift) state |= NH_API_MODIFIER_SHIFT;
    if (event.modifierFlags & NSEventModifierFlagControl) state |= NH_API_MODIFIER_CONTROL;
    if (event.modifierFlags & NSEventModifierFlagOption) state |= NH_API_MODIFIER_MOD1;
    if (event.modifierFlags & NSEventModifierFlagCommand) state |= NH_API_MODIFIER_MOD4;
    
    NH_API_KEY_E special = 0;
    NH_API_TRIGGER_E trigger = NH_API_TRIGGER_PRESS;
 
    switch (event.keyCode) {
        case kVK_Control:
            if (event.modifierFlags & NSEventModifierFlagControl) {
                special = NH_API_KEY_CONTROL_L;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_CONTROL_L;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;

        case kVK_RightControl:
            if (event.modifierFlags & NSEventModifierFlagControl) {
                special = NH_API_KEY_CONTROL_R;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_CONTROL_R;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;

        case kVK_Option:
            if (event.modifierFlags & NSEventModifierFlagOption) {
                special = NH_API_KEY_OPTION_L;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_OPTION_L;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;

        case kVK_RightOption:
            if (event.modifierFlags & NSEventModifierFlagOption) {
                special = NH_API_KEY_OPTION_R;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_OPTION_R;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;

        case kVK_Command:
            if (event.modifierFlags & NSEventModifierFlagCommand) {
                special = NH_API_KEY_COMMAND_L;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_COMMAND_L;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;

        case kVK_RightCommand:
            if (event.modifierFlags & NSEventModifierFlagCommand) {
                special = NH_API_KEY_COMMAND_R;
                trigger = NH_API_TRIGGER_PRESS;
            } else {
                special = NH_API_KEY_COMMAND_R;
                trigger = NH_API_TRIGGER_RELEASE;
            }
            break;
    }

    nh_wsi_sendKeyboardEvent(Window_p, codepoint, special, trigger, state);
}

@end

// C interface implementations

NH_API_RESULT nh_wsi_createCocoaWindow(
    nh_wsi_Window *Window_p, nh_wsi_WindowConfig Config, nh_gfx_SurfaceRequirements *Requirements_p)
{
    @autoreleasepool {
        CustomWindowDelegate *delegate = [[CustomWindowDelegate alloc] initWithWindow:(nh_wsi_Window*)Window_p];
        
        NSRect screenRect = [[NSScreen mainScreen] frame];
        NSRect contentRect = NSMakeRect(Config.Position.x,
                                      screenRect.size.height - Config.Position.y - Config.Size.height,
                                      Config.Size.width,
                                      Config.Size.height);
        
        // 1. Style Mask: Use Titled + FullSizeContentView to draw under the titlebar area
        NSWindowStyleMask styleMask = NSWindowStyleMaskTitled |
                                      NSWindowStyleMaskClosable |
                                      NSWindowStyleMaskMiniaturizable |
                                      NSWindowStyleMaskFullSizeContentView;
        
        if (Config.resizable) {
            styleMask |= NSWindowStyleMaskResizable;
        }
        
        CustomWindow *window = [[CustomWindow alloc] initWithWindow:(nh_wsi_Window*)Window_p
                                                    contentRect:contentRect
                                                      styleMask:styleMask
                                                        backing:NSBackingStoreBuffered
                                                          defer:NO];
        
        if (!window) {
            return NH_API_ERROR_BAD_STATE;
        }
        
        // 2. Window Transparency & Visuals
        window.opaque = YES;
        window.backgroundColor = [NSColor blackColor];
        window.titlebarAppearsTransparent = YES;
        window.titleVisibility = NSWindowTitleHidden;
        
        // OpenGL contexts require a non-layer-backed view on macOS.
        CustomView *view = [[CustomView alloc] initWithFrame:[window.contentView bounds]];
        view.Window_p = Window_p;
        view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        view.wantsLayer = NO;
        
        [window setContentView:view];
        [window setDelegate:delegate];
        [window setTitle:[NSString stringWithUTF8String:Config.title_p]];
        [window setAcceptsMouseMovedEvents:YES];
        [window makeFirstResponder:view];
        
// Hide the traffic light buttons
[[window standardWindowButton:NSWindowCloseButton] setHidden:YES];
[[window standardWindowButton:NSWindowMiniaturizeButton] setHidden:YES];
[[window standardWindowButton:NSWindowZoomButton] setHidden:YES];

        // Store references
        Window_p->Cocoa.Handle = (__bridge_retained void*)window;
        Window_p->Cocoa.Delegate = (__bridge_retained void*)delegate;
        
        [window makeKeyAndOrderFront:nil];
    }
    
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_destroyCocoaWindow(
    nh_wsi_CocoaWindow *Window_p)
{
    @autoreleasepool {
        if (Window_p->Handle) {
            CustomWindow *window = (__bridge_transfer CustomWindow*)Window_p->Handle;
            [window setDelegate:nil];
            [window close];
            Window_p->Handle = NULL;
        }
        
        if (Window_p->Delegate) {
            CustomWindowDelegate *delegate = (__bridge_transfer CustomWindowDelegate*)Window_p->Delegate;
            Window_p->Delegate = NULL;
        }
        
        if (Window_p->Layer) {
            CAMetalLayer *layer = (__bridge_transfer CAMetalLayer*)Window_p->Layer;
            Window_p->Layer = NULL;
        }
    }
    
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_setCocoaClipboardOwner(
    nh_wsi_CocoaWindow *Window_p, const char *text_p)
{
    @autoreleasepool {
        NSString *text = [NSString stringWithUTF8String:text_p];
        if (!text) return NH_API_ERROR_BAD_STATE;
        NSPasteboard *pasteboard = [NSPasteboard generalPasteboard];
        [pasteboard clearContents];
        if (![pasteboard setString:text forType:NSPasteboardTypeString]) return NH_API_ERROR_BAD_STATE;
    }
    return NH_API_SUCCESS;
}

bool nh_wsi_isCocoaClipboardOwner(
    nh_wsi_CocoaWindow *Window_p)
{
    return false;
}

NH_API_RESULT nh_wsi_requestCocoaClipboardConversion(
    nh_wsi_CocoaWindow *Window_p)
{
    @autoreleasepool {
        NSPasteboard *pasteboard = [NSPasteboard generalPasteboard];
        NSString *string = [pasteboard stringForType:NSPasteboardTypeString];
        if (string) {
            const char *utf8 = [string UTF8String];
            return nh_wsi_setClipboard(utf8,strlen(utf8),false);
        }
    }
    return NH_API_SUCCESS;
}

static const short NH_COCOA_WAKE_SUBTYPE = 0x4e48;
static bool NH_COCOA_WAKE_PENDING;

void nh_wsi_wakeCocoa(void)
{
    if (__atomic_exchange_n(&NH_COCOA_WAKE_PENDING, true, __ATOMIC_ACQ_REL)) return;
    @autoreleasepool {
        NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
            location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
            subtype:NH_COCOA_WAKE_SUBTYPE data1:0 data2:0];
        [NSApp postEvent:event atStart:NO];
    }
}

static NH_API_RESULT nh_wsi_cocoaInput(int milliseconds, bool *idle_p)
{
    @autoreleasepool {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                           untilDate:milliseconds ?
                                               [NSDate dateWithTimeIntervalSinceNow:milliseconds / 1000.0] :
                                               [NSDate distantPast]
                                              inMode:NSDefaultRunLoopMode
                                             dequeue:YES];
        if (event) {
            if (event.type == NSEventTypeApplicationDefined && event.subtype == NH_COCOA_WAKE_SUBTYPE)
                __atomic_store_n(&NH_COCOA_WAKE_PENDING, false, __ATOMIC_RELEASE);
            else [NSApp sendEvent:event];
            *idle_p = false;
        } else {
            *idle_p = true;
        }
    }
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_waitCocoaInput(int milliseconds, bool *idle_p)
{
    if (milliseconds < 0 || !idle_p || ![NSThread isMainThread] || !NSApp) {
        fprintf(stderr, "Netzhaut: invalid Cocoa event wait\n");
        return NH_API_ERROR_BAD_STATE;
    }
    return nh_wsi_cocoaInput(milliseconds, idle_p);
}

NH_API_RESULT nh_wsi_getCocoaInput(
    nh_wsi_Window *Window_p, bool *idle_p)
{
    (void)Window_p;
    return nh_wsi_cocoaInput(0, idle_p);
}

NH_API_RESULT nh_wsi_moveCocoaWindow(
    nh_wsi_CocoaWindow *Window_p)
{
    @autoreleasepool {
        CustomWindow *window = (__bridge CustomWindow*)Window_p->Handle;
        if (!window) {
            return NH_API_ERROR_BAD_STATE;
        }

        // Get current mouse position
        NSPoint mouseLocation = [NSEvent mouseLocation];
        
        // Convert coordinates from bottom-left to top-left origin
        NSRect screenRect = [[NSScreen mainScreen] frame];
        NSRect frame = window.frame;
        frame.origin.x = mouseLocation.x;
        frame.origin.y = screenRect.size.height - mouseLocation.y - frame.size.height;
        
        [window setFrame:frame display:YES];
    }
    return NH_API_SUCCESS;
} 

NH_API_RESULT nh_wsi_getCocoaWindowSize(
    nh_wsi_CocoaWindow *Window_p, int *x_p, int *y_p)
{
    if (!Window_p) {
        return NH_API_ERROR_BAD_STATE;
    }

    @autoreleasepool {
        CustomWindow *window = (__bridge CustomWindow*)Window_p->Handle;
        if (!window) {
            return NH_API_ERROR_BAD_STATE;
        }

        NSRect frame = [window frame];

        // Get backing scale factor (1.0 for non-Retina, 2.0 for Retina, etc.)
        CGFloat scaleFactor = [window backingScaleFactor];
        *x_p = frame.size.width * scaleFactor;
        *y_p = frame.size.height * scaleFactor;
    }

    return NH_API_SUCCESS;
}

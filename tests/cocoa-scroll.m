#import "../src/lib/nh-wsi/Platforms/Cocoa/Window.m"

#include <assert.h>

static int mouse_x, mouse_y, mouse_calls;
static NH_API_TRIGGER_E mouse_trigger;
static NH_API_MOUSE_E mouse_type;
static NH_API_TRIGGER_E phase_triggers[16];
static NH_API_GESTURE_SOURCE_E phase_sources[16];
static int phase_mouse_calls[16];
static int phase_calls;

void nh_wsi_sendMouseEvent(nh_wsi_Window *window, int x, int y,
    NH_API_TRIGGER_E trigger, NH_API_MOUSE_E type)
{
    assert(window);
    mouse_x = x;
    mouse_y = y;
    mouse_trigger = trigger;
    mouse_type = type;
    ++mouse_calls;
}

void nh_wsi_sendScrollGestureEvent(nh_wsi_Window *window, NH_API_TRIGGER_E trigger,
    NH_API_GESTURE_SOURCE_E source, float x, float y)
{
    assert(window && x == 310 && y == 275 && phase_calls < 16);
    phase_triggers[phase_calls] = trigger;
    phase_sources[phase_calls] = source;
    phase_mouse_calls[phase_calls++] = mouse_calls;
}

@interface TestWindow : CustomWindow
@property CGFloat testScale;
@end
@implementation TestWindow
- (CGFloat)backingScaleFactor { return self.testScale ? self.testScale : 1; }
@end

@interface TestScrollEvent : NSEvent
@property NSPoint testLocation;
@property CGFloat testX;
@property CGFloat testY;
@property NSEventPhase testPhase;
@property NSEventPhase testMomentumPhase;
@end
@implementation TestScrollEvent
- (NSPoint)locationInWindow { return self.testLocation; }
- (BOOL)hasPreciseScrollingDeltas { return YES; }
- (CGFloat)scrollingDeltaX { return self.testX; }
- (CGFloat)scrollingDeltaY { return self.testY; }
- (NSEventPhase)phase { return self.testPhase; }
- (NSEventPhase)momentumPhase { return self.testMomentumPhase; }
@end

int main(void)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        nh_wsi_Window window = {0};
        TestWindow *native = [[TestWindow alloc] initWithWindow:&window
            contentRect:NSMakeRect(240, 180, 400, 300)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        native.releasedWhenClosed = NO;
        native.testScale = 2;
        TestScrollEvent *event = [TestScrollEvent new];
        event.testLocation = NSMakePoint(30, 250);
        event.testY = -1;
        [native scrollWheel:event];
        assert(mouse_calls == 1 && mouse_x == 60 && mouse_y == 100 &&
            mouse_trigger == NH_API_TRIGGER_DOWN && mouse_type == NH_API_MOUSE_SCROLL);
        [native mouseDragged:event];
        assert(mouse_calls == 2 && mouse_x == 60 && mouse_y == 100 &&
            mouse_trigger == NH_API_TRIGGER_MOVE && mouse_type == NH_API_MOUSE_LEFT);
        native.testScale = 1;
        event.testLocation = NSMakePoint(310, 25);
        event.testX = 2;
        event.testY = 1;
        [native scrollWheel:event];
        assert(mouse_calls == 3 && mouse_x == 310 && mouse_y == 275 &&
            mouse_trigger == NH_API_TRIGGER_RIGHT && mouse_type == NH_API_MOUSE_SCROLL);
        [native mouseDragged:event];
        assert(mouse_calls == 4 && mouse_x == 310 && mouse_y == 275 &&
            mouse_trigger == NH_API_TRIGGER_MOVE && mouse_type == NH_API_MOUSE_LEFT);
        assert(phase_calls == 0);

        event.testX = 0;
        event.testY = -1;
        event.testPhase = NSEventPhaseBegan;
        [native scrollWheel:event];
        assert(phase_calls == 1 && phase_triggers[0] == NH_API_TRIGGER_PRESS &&
            phase_sources[0] == NH_API_GESTURE_SOURCE_SCROLL && phase_mouse_calls[0] == 4);
        event.testPhase = NSEventPhaseChanged;
        [native scrollWheel:event];
        assert(phase_calls == 1);
        event.testY = 0;
        event.testPhase = NSEventPhaseEnded;
        [native scrollWheel:event];
        assert(phase_calls == 2 && phase_triggers[1] == NH_API_TRIGGER_RELEASE &&
            phase_sources[1] == NH_API_GESTURE_SOURCE_SCROLL && phase_mouse_calls[1] == 6);
        event.testPhase = NSEventPhaseNone;
        event.testMomentumPhase = NSEventPhaseBegan;
        event.testY = -1;
        [native scrollWheel:event];
        assert(phase_calls == 3 && phase_triggers[2] == NH_API_TRIGGER_PRESS &&
            phase_sources[2] == NH_API_GESTURE_SOURCE_SCROLL_MOMENTUM && phase_mouse_calls[2] == 6);
        event.testY = 0;
        event.testMomentumPhase = NSEventPhaseEnded;
        [native scrollWheel:event];
        assert(phase_calls == 4 && phase_triggers[3] == NH_API_TRIGGER_RELEASE &&
            phase_sources[3] == NH_API_GESTURE_SOURCE_SCROLL_MOMENTUM && phase_mouse_calls[3] == 7);
        event.testMomentumPhase = NSEventPhaseNone;
        event.testPhase = NSEventPhaseCancelled;
        [native scrollWheel:event];
        assert(phase_calls == 5 && phase_triggers[4] == NH_API_TRIGGER_CANCEL &&
            phase_sources[4] == NH_API_GESTURE_SOURCE_SCROLL);
        [native close];
    }
    return 0;
}

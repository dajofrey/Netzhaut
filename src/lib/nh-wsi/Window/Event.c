// LICENSE NOTICE ==================================================================================

/**
 * Netzhaut - Web Browser Engine
 * Copyright (C) 2022  Dajo Frey
 * Published under GNU LGPL. See Netzhaut/LICENSE.LGPL file.
 */

// INCLUDES =======================================================================================

#include "Event.h"
#include "Window.h"

#include "../../nh-core/Util/RingBuffer.h"

#include <string.h>

// HELPER ==========================================================================================

static nh_api_WSIEvent nh_wsi_initEvent(
    NH_API_WSI_EVENT_E type)
{
    nh_api_WSIEvent Event;
    memset(&Event, 0, sizeof(nh_api_WSIEvent));
    Event.type = type;
 
    return Event;
}

// SEND ============================================================================================

void nh_wsi_sendWindowEvent(
    nh_wsi_Window *Window_p, NH_API_WINDOW_E type, int x, int y, int width, int height,
    int pixelWidth, int pixelHeight)
{
    if (!Window_p) return;

    nh_api_WSIEvent Event = nh_wsi_initEvent(NH_API_WSI_EVENT_WINDOW);

    Event.Window.type        = type;
    Event.Window.Position.x  = x;
    Event.Window.Position.y  = y;
    Event.Window.PixelSize.width  = pixelWidth;
    Event.Window.PixelSize.height = pixelHeight;

    if (Window_p->callback_f != NULL) {
        Window_p->callback_f((nh_api_Window*)Window_p, Event);
    }

    nh_api_WSIEvent *Event_p = (nh_api_WSIEvent*)nh_core_advanceRingBuffer(&Window_p->Events);
    if (Event_p) {
        *Event_p = Event;
    }

    return;
}

void nh_wsi_sendMouseEvent(
    nh_wsi_Window *Window_p, int x, int y, NH_API_TRIGGER_E trigger, NH_API_MOUSE_E type)
{
    if (!Window_p) return;

    nh_api_WSIEvent Event = nh_wsi_initEvent(NH_API_WSI_EVENT_MOUSE);

    Event.Mouse.Position.x = x;
    Event.Mouse.Position.y = y;
    Event.Mouse.trigger = trigger;
    Event.Mouse.type = type;

    if (Window_p->callback_f) {
        Window_p->callback_f((nh_api_Window*)Window_p, Event);
    }

    nh_api_WSIEvent *Event_p = (nh_api_WSIEvent*)nh_core_advanceRingBuffer(&Window_p->Events);
    if (Event_p) {
        *Event_p = Event;
    }

    return;
}

void nh_wsi_sendKeyboardEvent(
    nh_wsi_Window *Window_p, NH_ENCODING_UTF32 codepoint, NH_API_KEY_E special, NH_API_TRIGGER_E trigger,
    NH_API_MODIFIER_FLAG state)
{
    if (!Window_p) return;

    nh_api_WSIEvent Event = nh_wsi_initEvent(NH_API_WSI_EVENT_KEYBOARD);

    Event.Keyboard.codepoint = codepoint;
    Event.Keyboard.trigger = trigger;
    Event.Keyboard.special = special;
    Event.Keyboard.state = state;

    if (Window_p->callback_f) {
        Window_p->callback_f((nh_api_Window*)Window_p, Event);
    }

    nh_api_WSIEvent *Event_p = (nh_api_WSIEvent*)nh_core_advanceRingBuffer(&Window_p->Events);
    if (Event_p) {
        *Event_p = Event;
    }

    return;
}

void nh_wsi_sendStylusEvent(
    nh_wsi_Window *Window_p, int trigger, float x, float y, float pressure)
{
    if (!Window_p) return;

    nh_api_WSIEvent Event = nh_wsi_initEvent(NH_API_WSI_EVENT_STYLUS);

    Event.Stylus.trigger = trigger;
    Event.Stylus.x = x;
    Event.Stylus.y = y;
    Event.Stylus.pressure = pressure;

    if (Window_p->callback_f) {
        Window_p->callback_f((nh_api_Window*)Window_p, Event);
    }

    nh_api_WSIEvent *Event_p = (nh_api_WSIEvent*)nh_core_advanceRingBuffer(&Window_p->Events);
    if (Event_p) {
        *Event_p = Event;
    }

    return;
}

static void nh_wsi_sendGestureEventWithSource(
    nh_wsi_Window *Window_p, NH_API_TRIGGER_E trigger, int pointers, float x, float y,
    float deltaX, float deltaY, float scale, NH_API_GESTURE_SOURCE_E source)
{
    if (!Window_p) return;

    nh_api_WSIEvent Event = nh_wsi_initEvent(NH_API_WSI_EVENT_GESTURE);

    Event.Gesture.trigger = trigger;
    Event.Gesture.pointers = pointers;
    Event.Gesture.x = x;
    Event.Gesture.y = y;
    Event.Gesture.deltaX = deltaX;
    Event.Gesture.deltaY = deltaY;
    Event.Gesture.scale = scale;
    Event.Gesture.source = source;

    if (Window_p->callback_f) {
        Window_p->callback_f((nh_api_Window*)Window_p, Event);
    }

    nh_api_WSIEvent *Event_p = (nh_api_WSIEvent*)nh_core_advanceRingBuffer(&Window_p->Events);
    if (Event_p) {
        *Event_p = Event;
    }
}

void nh_wsi_sendGestureEvent(
    nh_wsi_Window *Window_p, NH_API_TRIGGER_E trigger, int pointers, float x, float y,
    float deltaX, float deltaY, float scale)
{
    nh_wsi_sendGestureEventWithSource(Window_p, trigger, pointers, x, y,
        deltaX, deltaY, scale, NH_API_GESTURE_SOURCE_TOUCH);
}

void nh_wsi_sendScrollGestureEvent(
    nh_wsi_Window *Window_p, NH_API_TRIGGER_E trigger, NH_API_GESTURE_SOURCE_E source, float x, float y)
{
    nh_wsi_sendGestureEventWithSource(Window_p, trigger, 0, x, y, 0, 0, 1, source);
}

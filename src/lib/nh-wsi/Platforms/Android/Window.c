#include "Window.h"
#include "Init.h"

#include "../../Window/Window.h"
#include "../../Window/Listener.h"
#include "../../Window/Event.h"

#include <android/input.h>
#include <android/keycodes.h>
#include <android/native_activity.h>
#include <android/configuration.h>
#include <android_native_app_glue.h>
#include <android/log.h>

#include <jni.h>
#include <pthread.h>
#include <string.h>
#include <math.h>

// Set on POINTER_UP/UP for unintentional touches like palms (Android 13+, missing in older NDK headers).
#ifndef AMOTION_EVENT_FLAG_CANCELED
#define AMOTION_EVENT_FLAG_CANCELED 0x20
#endif

static pthread_mutex_t NH_WSI_ANDROID_MUTEX = PTHREAD_MUTEX_INITIALIZER;
static struct android_app *NH_WSI_ANDROID_APP;
static void (*NH_WSI_ANDROID_PREVIOUS_COMMAND)(struct android_app *, int32_t);
static int32_t (*NH_WSI_ANDROID_PREVIOUS_INPUT)(struct android_app *, AInputEvent *);
static jmethodID NH_WSI_ANDROID_KEYBOARD_INPUT;
static bool NH_WSI_ANDROID_KEYBOARD_VISIBLE;

static float nh_wsi_androidGetScale(struct android_app *app_p)
{
    int density = app_p && app_p->config ? AConfiguration_getDensity(app_p->config) : 0;
    return density > 0 && density != ACONFIGURATION_DENSITY_ANY ?
        (float)density / 160.0f : 1.0f;
}

static bool nh_wsi_androidGetInsets(
    struct android_app *app_p, nh_wsi_Window *Window_p)
{
    if (!app_p || !app_p->activity || !Window_p) {
        return false;
    }

    JNIEnv *env = NULL;
    bool detach = false;
    jint status = (*app_p->activity->vm)->GetEnv(
        app_p->activity->vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*app_p->activity->vm)->AttachCurrentThread(
                app_p->activity->vm, &env, NULL) != JNI_OK) {
            __android_log_print(ANDROID_LOG_ERROR, "Netzhaut",
                "Could not attach to the Android VM to read window insets");
            return false;
        }
        detach = true;
    } else if (status != JNI_OK) {
        __android_log_print(ANDROID_LOG_ERROR, "Netzhaut",
            "Could not access the Android VM to read window insets");
        return false;
    }

    int top = Window_p->safeAreaTop;
    int bottom = Window_p->safeAreaBottom;
    int left = Window_p->safeAreaLeft;
    int right = Window_p->safeAreaRight;
    int keyboardBottom = 0;
    bool success = false;

    jclass versionClass = (*env)->FindClass(env, "android/os/Build$VERSION");
    jfieldID sdkField = versionClass ? (*env)->GetStaticFieldID(
        env, versionClass, "SDK_INT", "I") : NULL;
    int sdkVersion = sdkField ? (*env)->GetStaticIntField(env, versionClass, sdkField) : 0;

    jclass activityClass = (*env)->GetObjectClass(env, app_p->activity->clazz);
    jmethodID getWindow = activityClass ? (*env)->GetMethodID(
        env, activityClass, "getWindow", "()Landroid/view/Window;") : NULL;
    jobject window = getWindow ? (*env)->CallObjectMethod(
        env, app_p->activity->clazz, getWindow) : NULL;
    jclass windowClass = window ? (*env)->GetObjectClass(env, window) : NULL;
    jmethodID getDecorView = windowClass ? (*env)->GetMethodID(
        env, windowClass, "getDecorView", "()Landroid/view/View;") : NULL;
    jobject decorView = getDecorView ? (*env)->CallObjectMethod(
        env, window, getDecorView) : NULL;
    jclass viewClass = decorView ? (*env)->GetObjectClass(env, decorView) : NULL;
    jmethodID getRootWindowInsets = viewClass ? (*env)->GetMethodID(
        env, viewClass, "getRootWindowInsets", "()Landroid/view/WindowInsets;") : NULL;
    jobject insets = getRootWindowInsets ? (*env)->CallObjectMethod(
        env, decorView, getRootWindowInsets) : NULL;

    if (insets && sdkVersion >= 30) {
        jclass typeClass = (*env)->FindClass(env, "android/view/WindowInsets$Type");
        jmethodID systemBarsMethod = typeClass ? (*env)->GetStaticMethodID(
            env, typeClass, "systemBars", "()I") : NULL;
        jmethodID displayCutoutMethod = typeClass ? (*env)->GetStaticMethodID(
            env, typeClass, "displayCutout", "()I") : NULL;
        jmethodID imeMethod = typeClass ? (*env)->GetStaticMethodID(
            env, typeClass, "ime", "()I") : NULL;
        jclass insetsClass = (*env)->GetObjectClass(env, insets);
        jmethodID getInsets = insetsClass ? (*env)->GetMethodID(
            env, insetsClass, "getInsets", "(I)Landroid/graphics/Insets;") : NULL;

        if (systemBarsMethod && displayCutoutMethod && imeMethod && getInsets) {
            jint safeTypes = (*env)->CallStaticIntMethod(env, typeClass, systemBarsMethod)
                | (*env)->CallStaticIntMethod(env, typeClass, displayCutoutMethod);
            jobject safeInsets = (*env)->CallObjectMethod(env, insets, getInsets, safeTypes);
            jobject imeInsets = (*env)->CallObjectMethod(
                env, insets, getInsets,
                (*env)->CallStaticIntMethod(env, typeClass, imeMethod));
            jclass pixelInsetsClass = (*env)->FindClass(env, "android/graphics/Insets");
            jfieldID topField = pixelInsetsClass ? (*env)->GetFieldID(env, pixelInsetsClass, "top", "I") : NULL;
            jfieldID bottomField = pixelInsetsClass ? (*env)->GetFieldID(env, pixelInsetsClass, "bottom", "I") : NULL;
            jfieldID leftField = pixelInsetsClass ? (*env)->GetFieldID(env, pixelInsetsClass, "left", "I") : NULL;
            jfieldID rightField = pixelInsetsClass ? (*env)->GetFieldID(env, pixelInsetsClass, "right", "I") : NULL;
            if (safeInsets && imeInsets && topField && bottomField && leftField && rightField) {
                top = (*env)->GetIntField(env, safeInsets, topField);
                bottom = (*env)->GetIntField(env, safeInsets, bottomField);
                left = (*env)->GetIntField(env, safeInsets, leftField);
                right = (*env)->GetIntField(env, safeInsets, rightField);
                keyboardBottom = (*env)->GetIntField(env, imeInsets, bottomField);
                success = true;
            }
            if (safeInsets) (*env)->DeleteLocalRef(env, safeInsets);
            if (imeInsets) (*env)->DeleteLocalRef(env, imeInsets);
            if (pixelInsetsClass) (*env)->DeleteLocalRef(env, pixelInsetsClass);
        }
        if (typeClass) (*env)->DeleteLocalRef(env, typeClass);
        if (insetsClass) (*env)->DeleteLocalRef(env, insetsClass);
    } else if (insets) {
        jclass insetsClass = (*env)->GetObjectClass(env, insets);
        jmethodID topMethod = insetsClass ? (*env)->GetMethodID(
            env, insetsClass, "getSystemWindowInsetTop", "()I") : NULL;
        jmethodID bottomMethod = insetsClass ? (*env)->GetMethodID(
            env, insetsClass, "getSystemWindowInsetBottom", "()I") : NULL;
        jmethodID leftMethod = insetsClass ? (*env)->GetMethodID(
            env, insetsClass, "getSystemWindowInsetLeft", "()I") : NULL;
        jmethodID rightMethod = insetsClass ? (*env)->GetMethodID(
            env, insetsClass, "getSystemWindowInsetRight", "()I") : NULL;
        if (topMethod && bottomMethod && leftMethod && rightMethod) {
            top = (*env)->CallIntMethod(env, insets, topMethod);
            bottom = (*env)->CallIntMethod(env, insets, bottomMethod);
            left = (*env)->CallIntMethod(env, insets, leftMethod);
            right = (*env)->CallIntMethod(env, insets, rightMethod);
            success = true;
        }
        if (insetsClass) (*env)->DeleteLocalRef(env, insetsClass);
    }

    if (success && decorView) {
        jclass viewClass = (*env)->GetObjectClass(env, decorView);
        jmethodID getHeight = viewClass ? (*env)->GetMethodID(
            env, viewClass, "getHeight", "()I") : NULL;
        jmethodID getLocationOnScreen = viewClass ? (*env)->GetMethodID(
            env, viewClass, "getLocationOnScreen", "([I)V") : NULL;
        jmethodID getWindowVisibleDisplayFrame = viewClass ? (*env)->GetMethodID(
            env, viewClass, "getWindowVisibleDisplayFrame", "(Landroid/graphics/Rect;)V") : NULL;
        jclass rectClass = (*env)->FindClass(env, "android/graphics/Rect");
        jmethodID rectConstructor = rectClass ? (*env)->GetMethodID(
            env, rectClass, "<init>", "()V") : NULL;
        jfieldID rectBottom = rectClass ? (*env)->GetFieldID(env, rectClass, "bottom", "I") : NULL;
        if (getHeight && getLocationOnScreen && getWindowVisibleDisplayFrame
         && rectConstructor && rectBottom) {
            jintArray location = (*env)->NewIntArray(env, 2);
            jobject visibleFrame = (*env)->NewObject(env, rectClass, rectConstructor);
            if (location && visibleFrame) {
                (*env)->CallVoidMethod(env, decorView, getLocationOnScreen, location);
                (*env)->CallVoidMethod(env, decorView, getWindowVisibleDisplayFrame, visibleFrame);
                jint screenLocation[2] = {0, 0};
                (*env)->GetIntArrayRegion(env, location, 0, 2, screenLocation);
                int viewBottom = screenLocation[1] + (*env)->CallIntMethod(env, decorView, getHeight);
                int visibleBottom = (*env)->GetIntField(env, visibleFrame, rectBottom);
                keyboardBottom = viewBottom > visibleBottom ? viewBottom - visibleBottom : 0;
            }
            if (location) (*env)->DeleteLocalRef(env, location);
            if (visibleFrame) (*env)->DeleteLocalRef(env, visibleFrame);
        }
        if (rectClass) (*env)->DeleteLocalRef(env, rectClass);
        if (viewClass) (*env)->DeleteLocalRef(env, viewClass);
    }

    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        success = false;
    }
    if (insets) (*env)->DeleteLocalRef(env, insets);
    if (decorView) (*env)->DeleteLocalRef(env, decorView);
    if (viewClass) (*env)->DeleteLocalRef(env, viewClass);
    if (window) (*env)->DeleteLocalRef(env, window);
    if (windowClass) (*env)->DeleteLocalRef(env, windowClass);
    if (activityClass) (*env)->DeleteLocalRef(env, activityClass);
    if (versionClass) (*env)->DeleteLocalRef(env, versionClass);
    if (detach) {
        (*app_p->activity->vm)->DetachCurrentThread(app_p->activity->vm);
    }

    if (!success) {
        __android_log_print(ANDROID_LOG_WARN, "Netzhaut",
            "Could not read Android window insets; retaining previous values");
        return false;
    }
    Window_p->safeAreaTop = top;
    Window_p->safeAreaBottom = bottom;
    Window_p->safeAreaLeft = left;
    Window_p->safeAreaRight = right;
    Window_p->keyboardInsetBottom = keyboardBottom;
    return true;
}

static void nh_wsi_androidApplyContentRect(
    nh_wsi_Window *Window_p, const ARect *ContentRect_p, int width, int height)
{
    if (!Window_p || !ContentRect_p || width <= 0 || height <= 0
     || ContentRect_p->right <= ContentRect_p->left
     || ContentRect_p->bottom <= ContentRect_p->top) {
        return;
    }

    int top = ContentRect_p->top > 0 ? ContentRect_p->top : 0;
    int left = ContentRect_p->left > 0 ? ContentRect_p->left : 0;
    int right = width - ContentRect_p->right;
    int bottom = height - ContentRect_p->bottom;
    if (right < 0) right = 0;
    if (bottom < 0) bottom = 0;

    if (top > Window_p->safeAreaTop) Window_p->safeAreaTop = top;
    if (left > Window_p->safeAreaLeft) Window_p->safeAreaLeft = left;
    if (right > Window_p->safeAreaRight) Window_p->safeAreaRight = right;
    if (Window_p->keyboardInsetBottom == 0 && bottom > Window_p->safeAreaBottom) {
        Window_p->safeAreaBottom = bottom;
    }
    if (bottom > Window_p->keyboardInsetBottom) {
        Window_p->keyboardInsetBottom = bottom;
    }
}

static nh_api_Window *nh_wsi_getAndroidWindowForInput()
{
    for (int i = 0; i < NH_WSI_LISTENER.Windows.count; ++i) {
        nh_wsi_Window *Window_p = nh_core_getFromLinkedList(&NH_WSI_LISTENER.Windows, i);
        if (Window_p && Window_p->type == NH_WSI_TYPE_ANDROID) {
            return (nh_api_Window*)Window_p;
        }
    }
    return NULL;
}

static void nh_wsi_updateAndroidWindows(bool clearWindow)
{
    for (int i = 0; i < NH_WSI_LISTENER.Windows.count; ++i) {
        nh_wsi_Window *Window_p = nh_core_getFromLinkedList(&NH_WSI_LISTENER.Windows, i);
        if (!Window_p || Window_p->type != NH_WSI_TYPE_ANDROID) {
            continue;
        }

        pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
        ANativeWindow *NativeWindow_p = clearWindow || !NH_WSI_ANDROID_APP ?
            NULL : NH_WSI_ANDROID_APP->window;
        if (NativeWindow_p != Window_p->Android.Handle) {
            if (NativeWindow_p) {
                ANativeWindow_acquire(NativeWindow_p);
            }
            if (Window_p->Android.Handle) {
                ANativeWindow_release(Window_p->Android.Handle);
            }
            Window_p->Android.Handle = NativeWindow_p;
            ++Window_p->Android.generation;
        }
        ANativeWindow *CurrentWindow_p = Window_p->Android.Handle;
        int width = CurrentWindow_p ? ANativeWindow_getWidth(CurrentWindow_p) : 0;
        int height = CurrentWindow_p ? ANativeWindow_getHeight(CurrentWindow_p) : 0;
        float scale = nh_wsi_androidGetScale(NH_WSI_ANDROID_APP);
        ARect contentRect = {0, 0, 0, 0};
        if (!clearWindow && NH_WSI_ANDROID_APP) {
            pthread_mutex_lock(&NH_WSI_ANDROID_APP->mutex);
            contentRect = NH_WSI_ANDROID_APP->contentRect;
            pthread_mutex_unlock(&NH_WSI_ANDROID_APP->mutex);
        }
        Window_p->scale = scale;
        pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);

        if (clearWindow) {
            nh_wsi_sendWindowEvent(Window_p, NH_API_WINDOW_FOCUS_OUT, 0, 0, 0, 0, 0, 0);
        } else {
            nh_wsi_androidGetInsets(NH_WSI_ANDROID_APP, Window_p);
            nh_wsi_androidApplyContentRect(Window_p, &contentRect, width, height);
            nh_wsi_sendWindowEvent(Window_p, NH_API_WINDOW_CONFIGURE, 0, 0,
                (int)(width / scale), (int)(height / scale), width, height);
        }
    }
}

static void nh_wsi_androidOnAppCommand(
    struct android_app *app_p, int32_t command)
{
    switch (command) {
        case APP_CMD_INIT_WINDOW:
        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONTENT_RECT_CHANGED:
        case APP_CMD_CONFIG_CHANGED:
            nh_wsi_updateAndroidWindows(false);
            break;
        case APP_CMD_TERM_WINDOW:
        case APP_CMD_DESTROY:
            nh_wsi_updateAndroidWindows(true);
            break;
        case APP_CMD_GAINED_FOCUS:
        case APP_CMD_LOST_FOCUS: {
            NH_API_WINDOW_E type = command == APP_CMD_GAINED_FOCUS ?
                NH_API_WINDOW_FOCUS_IN : NH_API_WINDOW_FOCUS_OUT;
            for (int i = 0; i < NH_WSI_LISTENER.Windows.count; ++i) {
                nh_wsi_Window *Window_p = nh_core_getFromLinkedList(&NH_WSI_LISTENER.Windows, i);
                if (Window_p && Window_p->type == NH_WSI_TYPE_ANDROID) {
                    nh_wsi_sendWindowEvent(Window_p, type, 0, 0, 0, 0, 0, 0);
                }
            }
            break;
        }
    }

    if (NH_WSI_ANDROID_PREVIOUS_COMMAND) {
        NH_WSI_ANDROID_PREVIOUS_COMMAND(app_p, command);
    }
}

static NH_API_MODIFIER_FLAG nh_wsi_androidModifiers(int32_t state)
{
    NH_API_MODIFIER_FLAG modifiers = 0;
    if (state & AMETA_SHIFT_ON) modifiers |= NH_API_MODIFIER_SHIFT;
    if (state & AMETA_CAPS_LOCK_ON) modifiers |= NH_API_MODIFIER_LOCK;
    if (state & AMETA_CTRL_ON) modifiers |= NH_API_MODIFIER_CONTROL;
    if (state & AMETA_ALT_ON) modifiers |= NH_API_MODIFIER_MOD1;
    if (state & AMETA_META_ON) modifiers |= NH_API_MODIFIER_MOD4;
    return modifiers;
}

static NH_API_KEY_E nh_wsi_androidKey(int32_t keyCode)
{
    switch (keyCode) {
        case AKEYCODE_DEL: return NH_API_KEY_BACKSPACE;
        case AKEYCODE_TAB: return NH_API_KEY_TAB;
        case AKEYCODE_ENTER: return NH_API_KEY_RETURN;
        case AKEYCODE_ESCAPE: case AKEYCODE_BACK: return NH_API_KEY_ESCAPE;
        case AKEYCODE_FORWARD_DEL: return NH_API_KEY_DELETE;
        case AKEYCODE_SHIFT_LEFT: return NH_API_KEY_SHIFT_L;
        case AKEYCODE_SHIFT_RIGHT: return NH_API_KEY_SHIFT_R;
        case AKEYCODE_CTRL_LEFT: return NH_API_KEY_CONTROL_L;
        case AKEYCODE_CTRL_RIGHT: return NH_API_KEY_CONTROL_R;
        case AKEYCODE_ALT_LEFT: return NH_API_KEY_ALT_L;
        case AKEYCODE_ALT_RIGHT: return NH_API_KEY_ALT_R;
        case AKEYCODE_META_LEFT: return NH_API_KEY_SUPER_L;
        case AKEYCODE_META_RIGHT: return NH_API_KEY_SUPER_R;
        case AKEYCODE_MOVE_HOME: return NH_API_KEY_HOME;
        case AKEYCODE_DPAD_LEFT: return NH_API_KEY_LEFT;
        case AKEYCODE_DPAD_UP: return NH_API_KEY_UP;
        case AKEYCODE_DPAD_RIGHT: return NH_API_KEY_RIGHT;
        case AKEYCODE_DPAD_DOWN: return NH_API_KEY_DOWN;
        case AKEYCODE_PAGE_UP: return NH_API_KEY_PAGE_UP;
        case AKEYCODE_PAGE_DOWN: return NH_API_KEY_PAGE_DOWN;
        case AKEYCODE_MOVE_END: return NH_API_KEY_END;
        case AKEYCODE_F1: return NH_API_KEY_F1;
        case AKEYCODE_F2: return NH_API_KEY_F2;
        case AKEYCODE_F3: return NH_API_KEY_F3;
        case AKEYCODE_F4: return NH_API_KEY_F4;
        case AKEYCODE_F5: return NH_API_KEY_F5;
        case AKEYCODE_F6: return NH_API_KEY_F6;
        case AKEYCODE_F7: return NH_API_KEY_F7;
        case AKEYCODE_F8: return NH_API_KEY_F8;
        case AKEYCODE_F9: return NH_API_KEY_F9;
        case AKEYCODE_F10: return NH_API_KEY_F10;
        case AKEYCODE_F11: return NH_API_KEY_F11;
        case AKEYCODE_F12: return NH_API_KEY_F12;
        default: return NH_API_KEY_NONE;
    }
}

static NH_ENCODING_UTF32 nh_wsi_androidCodepoint(int32_t keyCode, int32_t metaState)
{
    bool shift = (metaState & AMETA_SHIFT_ON) != 0;
    if (keyCode >= AKEYCODE_A && keyCode <= AKEYCODE_Z) {
        bool uppercase = shift != ((metaState & AMETA_CAPS_LOCK_ON) != 0);
        return (NH_ENCODING_UTF32)((uppercase ? 'A' : 'a') + keyCode - AKEYCODE_A);
    }
    if (keyCode >= AKEYCODE_0 && keyCode <= AKEYCODE_9) {
        static const char shiftedDigits[] = ")!@#$%^&*(";
        int digit = keyCode - AKEYCODE_0;
        return (NH_ENCODING_UTF32)(shift ? shiftedDigits[digit] : '0' + digit);
    }
    switch (keyCode) {
        case AKEYCODE_SPACE: return ' ';
        case AKEYCODE_COMMA: return shift ? '<' : ',';
        case AKEYCODE_PERIOD: return shift ? '>' : '.';
        case AKEYCODE_MINUS: return shift ? '_' : '-';
        case AKEYCODE_EQUALS: return shift ? '+' : '=';
        case AKEYCODE_APOSTROPHE: return shift ? '"' : '\'';
        case AKEYCODE_SLASH: return shift ? '?' : '/';
        case AKEYCODE_SEMICOLON: return shift ? ':' : ';';
        case AKEYCODE_LEFT_BRACKET: return shift ? '{' : '[';
        case AKEYCODE_RIGHT_BRACKET: return shift ? '}' : ']';
        case AKEYCODE_BACKSLASH: return shift ? '|' : '\\';
        case AKEYCODE_GRAVE: return shift ? '~' : '`';
        default: return 0;
    }
}

static void nh_wsi_androidSendTouchScroll(
    nh_wsi_Window *Window_p, int x, int y, float deltaX, float deltaY,
    nh_wsi_AndroidWindow *Android_p)
{
    Android_p->touchScrollX += deltaX;
    Android_p->touchScrollY += deltaY;
    float threshold = 40.0f * Window_p->scale;

    while (Android_p->touchScrollX >= threshold) {
        if (!Android_p->touchScrolling) {
            nh_wsi_sendMouseEvent(Window_p, x, y,
                NH_API_TRIGGER_CANCEL, NH_API_MOUSE_LEFT);
            Android_p->touchScrolling = true;
        }
        nh_wsi_sendMouseEvent(Window_p, x, y,
            NH_API_TRIGGER_RIGHT, NH_API_MOUSE_SCROLL);
        Android_p->touchScrollX -= threshold;
    }
    while (Android_p->touchScrollX <= -threshold) {
        if (!Android_p->touchScrolling) {
            nh_wsi_sendMouseEvent(Window_p, x, y,
                NH_API_TRIGGER_CANCEL, NH_API_MOUSE_LEFT);
            Android_p->touchScrolling = true;
        }
        nh_wsi_sendMouseEvent(Window_p, x, y,
            NH_API_TRIGGER_LEFT, NH_API_MOUSE_SCROLL);
        Android_p->touchScrollX += threshold;
    }
    while (Android_p->touchScrollY >= threshold) {
        if (!Android_p->touchScrolling) {
            nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
                NH_API_TRIGGER_CANCEL, NH_API_MOUSE_LEFT);
            Android_p->touchScrolling = true;
        }
        nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
            NH_API_TRIGGER_UP, NH_API_MOUSE_SCROLL);
        Android_p->touchScrollY -= threshold;
    }
    while (Android_p->touchScrollY <= -threshold) {
        if (!Android_p->touchScrolling) {
            nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
                NH_API_TRIGGER_CANCEL, NH_API_MOUSE_LEFT);
            Android_p->touchScrolling = true;
        }
        nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
            NH_API_TRIGGER_DOWN, NH_API_MOUSE_SCROLL);
        Android_p->touchScrollY += threshold;
    }
}

static void nh_wsi_androidResetTouch(nh_wsi_AndroidWindow *Android_p)
{
    Android_p->touchActive = false;
    Android_p->touchScrolling = false;
    Android_p->touchScrollX = 0.0f;
    Android_p->touchScrollY = 0.0f;
}

/**
 * Stylus input is forwarded as dedicated stylus events, in addition to the regular mouse
 * emulation. Batched (historical) samples of move events are forwarded too, so that strokes
 * keep their full input resolution.
 */
static void nh_wsi_androidSendStylus(
    nh_wsi_Window *Window_p, AInputEvent *event_p, int32_t actionType, size_t pointerIndex)
{
    float x = AMotionEvent_getX(event_p, pointerIndex);
    float y = AMotionEvent_getY(event_p, pointerIndex);
    float pressure = AMotionEvent_getPressure(event_p, pointerIndex);

    switch (actionType) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            nh_wsi_beginAndroidOnyxStroke(&Window_p->Android.Onyx, x, y);
            nh_wsi_sendStylusEvent(Window_p, NH_API_TRIGGER_PRESS, x, y, pressure);
            break;
        case AMOTION_EVENT_ACTION_MOVE: {
            size_t history = AMotionEvent_getHistorySize(event_p);
            for (size_t h = 0; h < history; ++h) {
                nh_wsi_sendStylusEvent(Window_p, NH_API_TRIGGER_MOVE,
                    AMotionEvent_getHistoricalX(event_p, pointerIndex, h),
                    AMotionEvent_getHistoricalY(event_p, pointerIndex, h),
                    AMotionEvent_getHistoricalPressure(event_p, pointerIndex, h));
            }
            nh_wsi_sendStylusEvent(Window_p, NH_API_TRIGGER_MOVE, x, y, pressure);
            break;
        }
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
            nh_wsi_endOnyxStroke(&Window_p->Android.Onyx.Frame);
            nh_wsi_sendStylusEvent(Window_p, NH_API_TRIGGER_RELEASE, x, y, pressure);
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            nh_wsi_endOnyxStroke(&Window_p->Android.Onyx.Frame);
            nh_wsi_sendStylusEvent(Window_p, NH_API_TRIGGER_CANCEL, x, y, pressure);
            break;
    }
}

static void nh_wsi_androidEndGesture(
    nh_wsi_Window *Window_p, NH_API_TRIGGER_E trigger)
{
    nh_wsi_AndroidWindow *Android_p = &Window_p->Android;
    if (Android_p->Gesture.active) {
        nh_wsi_sendGestureEvent(Window_p, trigger, Android_p->Gesture.pointers,
            Android_p->Gesture.lastX, Android_p->Gesture.lastY, 0.0f, 0.0f, 1.0f);
        // Enough for the final frame to be rendered and shown by the panel.
        nh_wsi_scheduleAndroidOnyxPostDisable(&Android_p->Onyx, 600);
    }
    Android_p->Gesture.active = false;
}

/**
 * Recognizes combined one/two finger pan and pinch gestures, similar to Android's
 * ScaleGestureDetector. Every change of the finger set re-bases focus and span, so adding or
 * lifting fingers never causes jumps. Any stylus contact cancels the gesture (palm rejection).
 */
static void nh_wsi_androidUpdateGesture(
    nh_wsi_Window *Window_p, AInputEvent *event_p, int32_t actionType, size_t actionIndex)
{
    nh_wsi_AndroidWindow *Android_p = &Window_p->Android;

    switch (actionType) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
        case AMOTION_EVENT_ACTION_MOVE:
        case AMOTION_EVENT_ACTION_POINTER_UP:
        case AMOTION_EVENT_ACTION_UP:
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            nh_wsi_androidEndGesture(Window_p, NH_API_TRIGGER_CANCEL);
            Android_p->Gesture.pointers = 0;
            Android_p->Gesture.blocked = false;
            return;
        default:
            return;
    }

    bool lifting = actionType == AMOTION_EVENT_ACTION_POINTER_UP || actionType == AMOTION_EVENT_ACTION_UP;
    bool canceled = lifting && (AMotionEvent_getFlags(event_p) & AMOTION_EVENT_FLAG_CANCELED);
    size_t pointerCount = AMotionEvent_getPointerCount(event_p);

    int fingers = 0;
    bool stylus = false;
    float sumX = 0.0f, sumY = 0.0f;
    for (size_t i = 0; i < pointerCount; ++i) {
        if (lifting && i == actionIndex) {continue;}
        int32_t toolType = AMotionEvent_getToolType(event_p, i);
        if (toolType == AMOTION_EVENT_TOOL_TYPE_FINGER) {
            sumX += AMotionEvent_getX(event_p, i);
            sumY += AMotionEvent_getY(event_p, i);
            fingers++;
        } else if (toolType == AMOTION_EVENT_TOOL_TYPE_STYLUS || toolType == AMOTION_EVENT_TOOL_TYPE_ERASER) {
            stylus = true;
        }
    }

    if (stylus || canceled) {
        nh_wsi_androidEndGesture(Window_p, NH_API_TRIGGER_CANCEL);
        Android_p->Gesture.blocked = stylus || fingers > 0;
    }

    if (fingers == 0) {
        nh_wsi_androidEndGesture(Window_p, NH_API_TRIGGER_RELEASE);
        Android_p->Gesture.pointers = 0;
        Android_p->Gesture.blocked = false;
        return;
    }
    if (Android_p->Gesture.blocked) {return;}

    float focusX = sumX / fingers;
    float focusY = sumY / fingers;
    float span = 0.0f;
    if (fingers > 1) {
        for (size_t i = 0; i < pointerCount; ++i) {
            if (lifting && i == actionIndex) {continue;}
            if (AMotionEvent_getToolType(event_p, i) != AMOTION_EVENT_TOOL_TYPE_FINGER) {continue;}
            span += hypotf(AMotionEvent_getX(event_p, i) - focusX, AMotionEvent_getY(event_p, i) - focusY);
        }
        span /= fingers;
    }

    if (fingers != Android_p->Gesture.pointers) {
        Android_p->Gesture.pointers = fingers;
        Android_p->Gesture.lastX = Android_p->Gesture.startX = focusX;
        Android_p->Gesture.lastY = Android_p->Gesture.startY = focusY;
        Android_p->Gesture.lastSpan = Android_p->Gesture.startSpan = span;
        return;
    }

    if (!Android_p->Gesture.active) {
        float slop = 8.0f * (Window_p->scale > 0.0f ? Window_p->scale : 1.0f);
        float moved = hypotf(focusX - Android_p->Gesture.startX, focusY - Android_p->Gesture.startY);
        float spanned = fabsf(span - Android_p->Gesture.startSpan);
        if (moved < slop && spanned < slop) {return;}
        Android_p->Gesture.active = true;
        Android_p->Gesture.lastX = focusX;
        Android_p->Gesture.lastY = focusY;
        Android_p->Gesture.lastSpan = span;
        // The gesture changes what is on screen, so the frames must be shown again.
        nh_wsi_enableAndroidOnyxPost(&Android_p->Onyx);
        nh_wsi_sendGestureEvent(Window_p, NH_API_TRIGGER_PRESS, fingers, focusX, focusY, 0.0f, 0.0f, 1.0f);
        return;
    }

    float scale = fingers > 1 && Android_p->Gesture.lastSpan > 0.0f && span > 0.0f ?
        span / Android_p->Gesture.lastSpan : 1.0f;
    float deltaX = focusX - Android_p->Gesture.lastX;
    float deltaY = focusY - Android_p->Gesture.lastY;
    if (deltaX == 0.0f && deltaY == 0.0f && scale == 1.0f) {return;}

    Android_p->Gesture.lastX = focusX;
    Android_p->Gesture.lastY = focusY;
    Android_p->Gesture.lastSpan = span;
    nh_wsi_sendGestureEvent(Window_p, NH_API_TRIGGER_MOVE, fingers, focusX, focusY, deltaX, deltaY, scale);
}

static int32_t nh_wsi_androidOnInputEvent(
    struct android_app *app_p, AInputEvent *event_p)
{
    nh_api_Window *Window_p = nh_wsi_getAndroidWindowForInput();
    int handled = 0;

    if (Window_p && AInputEvent_getType(event_p) == AINPUT_EVENT_TYPE_MOTION) {
        int32_t action = AMotionEvent_getAction(event_p);
        int32_t actionType = action & AMOTION_EVENT_ACTION_MASK;
        size_t pointerIndex = (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
            AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        size_t pointerCount = AMotionEvent_getPointerCount(event_p);
        if (pointerCount > 0) {
            if (pointerIndex >= pointerCount) {
                pointerIndex = 0;
            }
            if (actionType == AMOTION_EVENT_ACTION_MOVE
             && ((nh_wsi_Window*)Window_p)->Android.touchActive) {
                for (size_t i = 0; i < pointerCount; ++i) {
                    if (AMotionEvent_getPointerId(event_p, i) == ((nh_wsi_Window*)Window_p)->Android.touchPointerId) {
                        pointerIndex = i;
                        break;
                    }
                }
            }
            float currentX = AMotionEvent_getX(event_p, pointerIndex);
            float currentY = AMotionEvent_getY(event_p, pointerIndex);
            int x = (int)currentX;
            int y = (int)currentY;
            int32_t toolType = AMotionEvent_getToolType(event_p, pointerIndex);
            nh_wsi_AndroidWindow *Android_p = &((nh_wsi_Window*)Window_p)->Android;
            if (toolType == AMOTION_EVENT_TOOL_TYPE_STYLUS) {
                nh_wsi_androidSendStylus((nh_wsi_Window*)Window_p, event_p, actionType, pointerIndex);
            }
            nh_wsi_androidUpdateGesture((nh_wsi_Window*)Window_p, event_p, actionType,
                (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT));
            switch (actionType) {
                case AMOTION_EVENT_ACTION_DOWN:
                    nh_wsi_androidResetTouch(Android_p);
                    if (toolType == AMOTION_EVENT_TOOL_TYPE_FINGER) {
                        Android_p->touchActive = true;
                        Android_p->touchPointerId = AMotionEvent_getPointerId(event_p, pointerIndex);
                        Android_p->touchLastX = currentX;
                        Android_p->touchLastY = currentY;
                    }
                    nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y, NH_API_TRIGGER_PRESS, NH_API_MOUSE_LEFT);
                    handled = 1;
                    break;
                case AMOTION_EVENT_ACTION_POINTER_DOWN:
                    nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y, NH_API_TRIGGER_PRESS, NH_API_MOUSE_LEFT);
                    handled = 1;
                    break;
                case AMOTION_EVENT_ACTION_UP:
                case AMOTION_EVENT_ACTION_POINTER_UP: {
                    bool activeTouch = Android_p->touchActive
                        && AMotionEvent_getPointerId(event_p, pointerIndex) == Android_p->touchPointerId;
                    if (!activeTouch || !Android_p->touchScrolling) {
                        nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
                            NH_API_TRIGGER_RELEASE, NH_API_MOUSE_LEFT);
                    }
                    if (activeTouch) {
                        nh_wsi_androidResetTouch(Android_p);
                    }
                    handled = 1;
                    break;
                }
                case AMOTION_EVENT_ACTION_CANCEL:
                    nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y, NH_API_TRIGGER_CANCEL, NH_API_MOUSE_LEFT);
                    nh_wsi_androidResetTouch(Android_p);
                    handled = 1;
                    break;
                case AMOTION_EVENT_ACTION_MOVE:
                case AMOTION_EVENT_ACTION_HOVER_MOVE:
                    if (Android_p->touchActive && toolType == AMOTION_EVENT_TOOL_TYPE_FINGER) {
                        float deltaX = currentX - Android_p->touchLastX;
                        float deltaY = currentY - Android_p->touchLastY;
                        Android_p->touchLastX = currentX;
                        Android_p->touchLastY = currentY;
                        nh_wsi_androidSendTouchScroll(
                            (nh_wsi_Window*)Window_p, x, y, deltaX, deltaY, Android_p);
                    }
                    nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y, NH_API_TRIGGER_MOVE, NH_API_MOUSE_MOVE);
                    handled = 1;
                    break;
                case AMOTION_EVENT_ACTION_SCROLL: {
                    float vertical = AMotionEvent_getAxisValue(event_p, AMOTION_EVENT_AXIS_VSCROLL, pointerIndex);
                    float horizontal = AMotionEvent_getAxisValue(event_p, AMOTION_EVENT_AXIS_HSCROLL, pointerIndex);
                    if (vertical != 0.0f) {
                        nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
                            vertical > 0.0f ? NH_API_TRIGGER_UP : NH_API_TRIGGER_DOWN, NH_API_MOUSE_SCROLL);
                    }
                    if (horizontal != 0.0f) {
                        nh_wsi_sendMouseEvent((nh_wsi_Window*)Window_p, x, y,
                            horizontal > 0.0f ? NH_API_TRIGGER_RIGHT : NH_API_TRIGGER_LEFT, NH_API_MOUSE_SCROLL);
                    }
                    handled = vertical != 0.0f || horizontal != 0.0f;
                    break;
                }
            }
        }
    } else if (Window_p && AInputEvent_getType(event_p) == AINPUT_EVENT_TYPE_KEY) {
        int32_t action = AKeyEvent_getAction(event_p);
        if (action == AKEY_EVENT_ACTION_DOWN || action == AKEY_EVENT_ACTION_UP) {
            int32_t keyCode = AKeyEvent_getKeyCode(event_p);
            int32_t metaState = AKeyEvent_getMetaState(event_p);
            NH_API_KEY_E special = nh_wsi_androidKey(keyCode);
            NH_ENCODING_UTF32 codepoint = special == NH_API_KEY_NONE ?
                nh_wsi_androidCodepoint(keyCode, metaState) : 0;
            if (special != NH_API_KEY_NONE || codepoint != 0) {
                nh_wsi_sendKeyboardEvent((nh_wsi_Window*)Window_p, codepoint, special,
                    action == AKEY_EVENT_ACTION_DOWN ? NH_API_TRIGGER_PRESS : NH_API_TRIGGER_RELEASE,
                    nh_wsi_androidModifiers(metaState));
                handled = 1;
            }
        }
    }

    int32_t previousResult = NH_WSI_ANDROID_PREVIOUS_INPUT ?
        NH_WSI_ANDROID_PREVIOUS_INPUT(app_p, event_p) : 0;
    return previousResult || handled;
}

NH_API_RESULT nh_wsi_setAndroidApp(
    struct android_app *app_p)
{
    if (!app_p) {
        return NH_API_ERROR_BAD_STATE;
    }

    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    if (NH_WSI_ANDROID_APP && NH_WSI_ANDROID_APP != app_p) {
        pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
        return NH_API_ERROR_BAD_STATE;
    }
    if (NH_WSI_ANDROID_APP == app_p) {
        bool callbacksInstalled = app_p->onAppCmd == nh_wsi_androidOnAppCommand &&
            app_p->onInputEvent == nh_wsi_androidOnInputEvent;
        pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
        return callbacksInstalled ? NH_API_SUCCESS : NH_API_ERROR_BAD_STATE;
    }

    NH_WSI_ANDROID_APP = app_p;
    NH_WSI_ANDROID_PREVIOUS_COMMAND = app_p->onAppCmd;
    NH_WSI_ANDROID_PREVIOUS_INPUT = app_p->onInputEvent;
    app_p->onAppCmd = nh_wsi_androidOnAppCommand;
    app_p->onInputEvent = nh_wsi_androidOnInputEvent;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);

    if (app_p->window) {
        nh_wsi_updateAndroidWindows(false);
    }
    return NH_API_SUCCESS;
}

void nh_wsi_terminateAndroid()
{
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    if (NH_WSI_ANDROID_APP) {
        if (NH_WSI_ANDROID_APP->onAppCmd == nh_wsi_androidOnAppCommand) {
            NH_WSI_ANDROID_APP->onAppCmd = NH_WSI_ANDROID_PREVIOUS_COMMAND;
        }
        if (NH_WSI_ANDROID_APP->onInputEvent == nh_wsi_androidOnInputEvent) {
            NH_WSI_ANDROID_APP->onInputEvent = NH_WSI_ANDROID_PREVIOUS_INPUT;
        }
    }
    NH_WSI_ANDROID_APP = NULL;
    NH_WSI_ANDROID_PREVIOUS_COMMAND = NULL;
    NH_WSI_ANDROID_PREVIOUS_INPUT = NULL;
    NH_WSI_ANDROID_KEYBOARD_INPUT = NULL;
    NH_WSI_ANDROID_KEYBOARD_VISIBLE = false;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
}

ANativeWindow *nh_wsi_acquireAndroidNativeWindow(
    nh_wsi_Window *Window_p, uint32_t *generation_p)
{
    if (!Window_p || Window_p->type != NH_WSI_TYPE_ANDROID) {
        return NULL;
    }

    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    ANativeWindow *NativeWindow_p = Window_p->Android.Handle;
    if (NativeWindow_p) {
        ANativeWindow_acquire(NativeWindow_p);
    }
    if (generation_p) {
        *generation_p = Window_p->Android.generation;
    }
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    return NativeWindow_p;
}

void nh_wsi_releaseAndroidNativeWindow(
    ANativeWindow *Window_p)
{
    if (Window_p) {
        ANativeWindow_release(Window_p);
    }
}

struct android_app *nh_wsi_getAndroidApp()
{
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    struct android_app *app_p = NH_WSI_ANDROID_APP;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    return app_p;
}

NH_API_RESULT nh_wsi_createAndroidWindow(
    nh_wsi_Window *Window_p, nh_wsi_WindowConfig Config,
    nh_gfx_SurfaceRequirements *Requirements_p)
{
    (void)Config;
    (void)Requirements_p;
    struct android_app *app_p = nh_wsi_getAndroidApp();
    if (!app_p || !app_p->window) {
        return NH_API_ERROR_BAD_STATE;
    }
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    ANativeWindow *NativeWindow_p = app_p->window;
    ANativeWindow_acquire(NativeWindow_p);
    Window_p->Android.Handle = NativeWindow_p;
    Window_p->Android.generation = 1;
    Window_p->scale = nh_wsi_androidGetScale(app_p);
    int width = ANativeWindow_getWidth(NativeWindow_p);
    int height = ANativeWindow_getHeight(NativeWindow_p);
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    nh_wsi_androidGetInsets(app_p, Window_p);
    ARect contentRect;
    pthread_mutex_lock(&app_p->mutex);
    contentRect = app_p->contentRect;
    pthread_mutex_unlock(&app_p->mutex);
    nh_wsi_androidApplyContentRect(Window_p, &contentRect, width, height);
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_destroyAndroidWindow(
    nh_wsi_AndroidWindow *Window_p)
{
    nh_wsi_closeAndroidOnyx(&Window_p->Onyx);
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    if (Window_p->Handle) {
        ANativeWindow_release(Window_p->Handle);
        Window_p->Handle = NULL;
    }
    ++Window_p->generation;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_moveAndroidWindow(nh_wsi_AndroidWindow *Window_p)
{
    (void)Window_p;
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_getAndroidWindowSize(
    nh_wsi_Window *Window_p, int *width_p, int *height_p)
{
    if (!Window_p || !width_p || !height_p) {
        return NH_API_ERROR_BAD_STATE;
    }
    ANativeWindow *NativeWindow_p = nh_wsi_acquireAndroidNativeWindow(Window_p, NULL);
    if (!NativeWindow_p) {
        return NH_API_ERROR_BAD_STATE;
    }
    *width_p = ANativeWindow_getWidth(NativeWindow_p);
    *height_p = ANativeWindow_getHeight(NativeWindow_p);
    nh_wsi_releaseAndroidNativeWindow(NativeWindow_p);
    return NH_API_SUCCESS;
}

static bool nh_wsi_androidKeyboardEnv(struct android_app *app_p, JNIEnv **env, bool *detach)
{
    *detach = false;
    JavaVM *vm = app_p->activity->vm;
    jint status = (*vm)->GetEnv(vm, (void**)env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        status = (*vm)->AttachCurrentThread(vm, env, NULL);
        *detach = status == JNI_OK;
    }
    if (status != JNI_OK) {
        __android_log_print(ANDROID_LOG_ERROR, "Netzhaut", "Could not access keyboard activity");
        return false;
    }
    return true;
}

static NH_API_RESULT nh_wsi_androidKeyboard(bool visible)
{
    struct android_app *app_p = nh_wsi_getAndroidApp();
    if (!app_p || !app_p->activity) {
        return NH_API_ERROR_BAD_STATE;
    }
    JNIEnv *env = NULL;
    bool detach;
    if (!nh_wsi_androidKeyboardEnv(app_p, &env, &detach)) return NH_API_ERROR_BAD_STATE;
    JavaVM *vm = app_p->activity->vm;
    jclass cls = (*env)->GetObjectClass(env, app_p->activity->clazz);
    jmethodID method = cls ? (*env)->GetMethodID(env, cls, "setNativeKeyboardVisible", "(Z)V") : NULL;
    NH_API_RESULT result = NH_API_SUCCESS;
    bool missingBridge = false;
    if (!method && (*env)->ExceptionCheck(env)) {
        jthrowable exception = (*env)->ExceptionOccurred(env);
        (*env)->ExceptionClear(env);
        jclass missingMethod = (*env)->FindClass(env, "java/lang/NoSuchMethodError");
        missingBridge = missingMethod && (*env)->IsInstanceOf(env, exception, missingMethod);
        if (missingMethod) (*env)->DeleteLocalRef(env, missingMethod);
        (*env)->DeleteLocalRef(env, exception);
    }
    if (method) {
        jmethodID input = (*env)->GetMethodID(env, cls, "takeNativeKeyboardInput", "()[I");
        if (input) {
            pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
            NH_WSI_ANDROID_KEYBOARD_INPUT = input;
            pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
            (*env)->CallVoidMethod(env, app_p->activity->clazz, method, (jboolean)visible);
        } else result = NH_API_ERROR_BAD_STATE;
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionDescribe(env);
            (*env)->ExceptionClear(env);
            result = NH_API_ERROR_BAD_STATE;
        }
    } else if (missingBridge) {
        // Hosts without a text-input bridge retain the NativeActivity keyboard path.
        if (visible)
            ANativeActivity_showSoftInput(app_p->activity, ANATIVEACTIVITY_SHOW_SOFT_INPUT_IMPLICIT);
        else
            ANativeActivity_hideSoftInput(app_p->activity, ANATIVEACTIVITY_HIDE_SOFT_INPUT_NOT_ALWAYS);
    } else {
        __android_log_print(ANDROID_LOG_ERROR, "Netzhaut", "Could not resolve keyboard activity bridge");
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionDescribe(env);
            (*env)->ExceptionClear(env);
        }
        result = NH_API_ERROR_BAD_STATE;
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (detach) (*vm)->DetachCurrentThread(vm);
    if (result == NH_API_SUCCESS) {
        pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
        NH_WSI_ANDROID_KEYBOARD_VISIBLE = visible;
        pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    }
    return result;
}

int nh_wsi_getAndroidIdleDelay(nh_wsi_Window *Window_p, int delayMs)
{
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    bool keyboardVisible = NH_WSI_ANDROID_KEYBOARD_VISIBLE;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    if (keyboardVisible && delayMs > 25) delayMs = 25;
    return Window_p ? nh_wsi_androidOnyxIdleDelay(&Window_p->Android.Onyx, delayMs) : delayMs;
}

NH_API_RESULT nh_wsi_showAndroidKeyboard(nh_wsi_AndroidWindow *Window_p)
{
    (void)Window_p;
    return nh_wsi_androidKeyboard(true);
}

NH_API_RESULT nh_wsi_hideAndroidKeyboard(nh_wsi_AndroidWindow *Window_p)
{
    (void)Window_p;
    return nh_wsi_androidKeyboard(false);
}

NH_API_RESULT nh_wsi_setAndroidStatusBarVisible(nh_wsi_AndroidWindow *Window_p, bool visible)
{
    (void)Window_p;
    struct android_app *app_p = nh_wsi_getAndroidApp();
    if (!app_p || !app_p->activity) {
        return NH_API_ERROR_BAD_STATE;
    }
    // Posted to the UI thread by the native activity, the resulting content rect change
    // updates the safe area and sends a configure event.
    ANativeActivity_setWindowFlags(app_p->activity,
        visible ? 0 : AWINDOW_FLAG_FULLSCREEN, visible ? AWINDOW_FLAG_FULLSCREEN : 0);
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_getAndroidInput(nh_wsi_Window *Window_p, bool *idle_p)
{
    if (!idle_p) {
        return NH_API_ERROR_BAD_STATE;
    }
    if (Window_p) {
        nh_wsi_updateAndroidOnyx(&Window_p->Android.Onyx);
    }
    *idle_p = true;
    pthread_mutex_lock(&NH_WSI_ANDROID_MUTEX);
    jmethodID input = NH_WSI_ANDROID_KEYBOARD_INPUT;
    pthread_mutex_unlock(&NH_WSI_ANDROID_MUTEX);
    if (!Window_p || !input) return NH_API_SUCCESS;
    struct android_app *app_p = nh_wsi_getAndroidApp();
    if (!app_p || !app_p->activity) return NH_API_ERROR_BAD_STATE;
    JNIEnv *env = NULL;
    bool detach;
    if (!nh_wsi_androidKeyboardEnv(app_p, &env, &detach)) return NH_API_ERROR_BAD_STATE;
    jintArray events = (*env)->CallObjectMethod(env, app_p->activity->clazz, input);
    NH_API_RESULT result = NH_API_SUCCESS;
    if (events && !(*env)->ExceptionCheck(env)) {
        jsize count = (*env)->GetArrayLength(env, events);
        jint *codepoints = (*env)->GetIntArrayElements(env, events, NULL);
        if (codepoints) {
            for (jsize i = 0; i < count; ++i)
                nh_wsi_sendKeyboardEvent(Window_p, codepoints[i], NH_API_KEY_NONE, NH_API_TRIGGER_PRESS, 0);
            (*env)->ReleaseIntArrayElements(env, events, codepoints, JNI_ABORT);
            *idle_p = count == 0;
        } else result = NH_API_ERROR_BAD_STATE;
    }
    if (result != NH_API_SUCCESS)
        __android_log_print(ANDROID_LOG_ERROR, "Netzhaut", "Could not acquire system keyboard input");
    if ((*env)->ExceptionCheck(env)) {
        __android_log_print(ANDROID_LOG_ERROR, "Netzhaut", "Could not read system keyboard input");
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
        result = NH_API_ERROR_BAD_STATE;
    }
    if (events) (*env)->DeleteLocalRef(env, events);
    if (detach) (*app_p->activity->vm)->DetachCurrentThread(app_p->activity->vm);
    return result;
}

NH_API_RESULT nh_wsi_setAndroidWindowDecorated(nh_wsi_AndroidWindow *Window_p, bool decorated)
{
    (void)Window_p;
    (void)decorated;
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_setAndroidWindowState(nh_wsi_AndroidWindow *Window_p, bool *state_p)
{
    (void)Window_p;
    (void)state_p;
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_setAndroidWindowType(nh_wsi_AndroidWindow *Window_p, NH_WSI_WINDOW_TYPE_E type)
{
    (void)Window_p;
    (void)type;
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_setAndroidWindowTitle(nh_wsi_AndroidWindow *Window_p, const char *title_p)
{
    (void)Window_p;
    (void)title_p;
    return NH_API_SUCCESS;
}

NH_API_RESULT nh_wsi_setAndroidMouseCursor(nh_wsi_AndroidWindow *Window_p, NH_WSI_CURSOR_E cursor)
{
    (void)Window_p;
    (void)cursor;
    return NH_API_SUCCESS;
}

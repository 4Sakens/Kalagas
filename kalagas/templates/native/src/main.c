/* Replaces the Activity and GLSurfaceView: it owns the window, the loop, input and saves.
 * Connect the game in hooks.c, not here. */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/log.h>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <jni.h>

#include "hooks.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "port", __VA_ARGS__)

__attribute__((weak)) jint JNI_OnLoad(JavaVM *vm, void *reserved) { return JNI_VERSION_1_6; }

static int width, height;

/* Files under /save survive a reload. Point the game's save path there. The game starts once they are loaded. */
EM_JS(void, load_saves_then_start, (void), {
    FS.mkdir("/save");
    FS.mount(IDBFS, {}, "/save");
    var busy = false;
    var sync = function () {
        if (busy) return;
        busy = true;
        FS.syncfs(false, function () { busy = false; });
    };
    FS.syncfs(true, function (e) {
        if (e) err("Saves are unavailable: " + e);
        else {
            document.addEventListener("visibilitychange", function () { if (document.hidden) sync(); });
            setInterval(sync, 15000);
        }
        _start_game();
    });
});

static void resize(void) {
    double w, h, ratio = emscripten_get_device_pixel_ratio();
    if (ratio > 2) ratio = 2; /* enough for a sharp picture, and much cheaper on tablets */
    emscripten_get_element_css_size("#canvas", &w, &h);
    if ((int)(w * ratio) == width && (int)(h * ratio) == height) return;
    width = (int)(w * ratio);
    height = (int)(h * ratio);
    emscripten_set_canvas_element_size("#canvas", width, height);
    glViewport(0, 0, width, height);
    game_resize(kalagas_jni_env(), width, height);
}

static EM_BOOL on_touch(int type, const EmscriptenTouchEvent *e, void *data) {
    double w, h;
    emscripten_get_element_css_size("#canvas", &w, &h);
    for (int i = 0; i < e->numTouches; i++) {
        const EmscriptenTouchPoint *t = &e->touches[i];
        if (!t->isChanged) continue;
        float x = t->targetX * width / w, y = t->targetY * height / h;
        enum TouchPhase phase = type == EMSCRIPTEN_EVENT_TOUCHSTART ? TOUCH_DOWN : type == EMSCRIPTEN_EVENT_TOUCHMOVE ? TOUCH_MOVE : TOUCH_UP;
        game_touch(kalagas_jni_env(), phase, (int)t->identifier, x, y);
    }
    return EM_TRUE;
}

/* A mouse acts as one finger, so the port works on computers too. */
static EM_BOOL on_mouse(int type, const EmscriptenMouseEvent *e, void *data) {
    static int held;
    double w, h;
    emscripten_get_element_css_size("#canvas", &w, &h);
    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN) held = 1;
    else if (!held) return EM_FALSE;
    enum TouchPhase phase = type == EMSCRIPTEN_EVENT_MOUSEDOWN ? TOUCH_DOWN : type == EMSCRIPTEN_EVENT_MOUSEMOVE ? TOUCH_MOVE : TOUCH_UP;
    if (phase == TOUCH_UP) held = 0;
    game_touch(kalagas_jni_env(), phase, 0, e->targetX * width / w, e->targetY * height / h);
    return EM_TRUE;
}

static void frame(void) {
    static double last;
    double now = emscripten_get_now(), dt = last ? (now - last) / 1000 : 1.0 / 60;
    last = now;
    resize();
    game_frame(kalagas_jni_env(), dt > 0.1 ? 0.1 : dt); /* after a pause, do not jump ahead */
    kalagas_jni_frame_end();
}

EMSCRIPTEN_KEEPALIVE void start_game(void) {
    JNI_OnLoad(kalagas_jni_vm(), 0);
    game_start(kalagas_jni_env());
    resize();
    LOG("started at %dx%d", width, height);
    emscripten_set_touchstart_callback("#canvas", 0, EM_FALSE, on_touch);
    emscripten_set_touchmove_callback("#canvas", 0, EM_FALSE, on_touch);
    emscripten_set_touchend_callback("#canvas", 0, EM_FALSE, on_touch);
    emscripten_set_touchcancel_callback("#canvas", 0, EM_FALSE, on_touch);
    emscripten_set_mousedown_callback("#canvas", 0, EM_FALSE, on_mouse);
    emscripten_set_mousemove_callback("#canvas", 0, EM_FALSE, on_mouse);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, 0, EM_FALSE, on_mouse);
    emscripten_set_main_loop(frame, 0, EM_FALSE);
}

int main(void) {
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.alpha = EM_FALSE; /* a see-through canvas is the usual reason a port looks washed out */
    attrs.depth = attrs.stencil = EM_TRUE;
#ifdef KALAGAS_GLES3
    attrs.majorVersion = 2;
#endif
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE gl = emscripten_webgl_create_context("#canvas", &attrs);
    if (gl <= 0) {
        __android_log_print(ANDROID_LOG_ERROR, "port", "this browser could not create a WebGL context");
        return 1;
    }
    emscripten_webgl_make_context_current(gl);
    load_saves_then_start();
    return 0;
}

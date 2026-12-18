/* Connect the game here. Until you do, the screen pulses, so you can check that the build works.
 * The game's native methods, with exact signatures, are in jni_exports.c. */
#include "hooks.h"
#include <GLES2/gl2.h>
#include <math.h>

void game_start(JNIEnv *env) {}
void game_resize(JNIEnv *env, int width, int height) {}
void game_touch(JNIEnv *env, enum TouchPhase phase, int finger, float x, float y) {}
void game_frame(JNIEnv *env, double seconds) {
    static double t;
    t += seconds;
    float pulse = 0.5f + 0.5f * sinf((float)t * 1.7f);
    glClearColor(0.05f, 0.12f + 0.2f * pulse, 0.2f + 0.3f * pulse, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

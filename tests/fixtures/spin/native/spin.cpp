// A small GLES2 scene written like an Android game: JNI both ways, assets, logs, heap, virtual calls, RegisterNatives.
#include <GLES2/gl2.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "spin", __VA_ARGS__)

struct Shape {
    virtual ~Shape() {}
    virtual int build(float *out) const = 0;
};
struct Polygon : Shape {
    int sides;
    float size;
    Polygon(int n, float s) : sides(n), size(s) {}
    int build(float *o) const override {
        for (int i = 0; i < sides; i++) {
            for (int k = 0; k < 3; k++) {
                float a = (float)(i + k - 1) / (float)sides * 6.2831853f, r = k ? size : 0;
                float hue = k ? (float)(i + k - 1) / (float)sides * 6.f : 0;
                *o++ = cosf(a) * r;
                *o++ = sinf(a) * r;
                *o++ = k ? fminf(1, fmaxf(0, fabsf(hue - 3) - 1)) : 1;
                *o++ = k ? fminf(1, fmaxf(0, 2 - fabsf(hue - 2))) : 1;
                *o++ = k ? fminf(1, fmaxf(0, 2 - fabsf(hue - 4))) : 1;
            }
        }
        return sides * 3;
    }
};
void operator delete(void *p, size_t) noexcept { free(p); }
void *operator new(size_t n) { return malloc(n); }
extern "C" void __cxa_pure_virtual() { abort(); }

static JavaVM *vm;
static GLuint program, buffer;
static int count, width = 1, height = 1, frames;
static float angle, speed = 1;
static const char *const fragment[] = { "precision mediump float;\n", "varying vec3 v;\n", "void main() { gl_FragColor = vec4(v, 1.0); }\n" };

static GLuint shader(GLenum kind, int n, const char *const *src) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, n, src, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char msg[300]; glGetShaderInfoLog(s, sizeof msg, nullptr, msg); LOG("shader: %s", msg); }
    return s;
}

static void created(JNIEnv *env, jclass) { // connected through RegisterNatives
    AAsset *a = AAssetManager_open(AAssetManager_fromJava(env, nullptr), "spin.vert", AASSET_MODE_BUFFER);
    char *src = (char *)calloc(1, AAsset_getLength(a) + 1);
    AAsset_read(a, src, AAsset_getLength(a));
    AAsset_close(a);
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, 1, &src));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, 3, fragment));
    free(src);
    glBindAttribLocation(program, 0, "p");
    glBindAttribLocation(program, 1, "c");
    glLinkProgram(program);
    Shape *s = new Polygon(6, 0.8f);
    float *data = (float *)malloc(64 * 15 * sizeof(float));
    count = s->build(data);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, count * 20, data, GL_STATIC_DRAW);
    free(data);
    delete s;
    LOG("%d vertices, GL %s", count, glGetString(GL_VERSION) ? "ready" : "missing");
}

extern "C" JNIEXPORT void JNICALL Java_com_kalagas_spin_MainActivity_onSurfaceChanged(JNIEnv *, jclass, jint w, jint h) {
    width = w;
    height = h;
    LOG("surface %dx%d, aspect %.3f", w, h, (double)w / h);
}
extern "C" JNIEXPORT void JNICALL Java_com_kalagas_spin_MainActivity_onDrawFrame(JNIEnv *env, jclass cls, jfloat dt) {
    angle += dt * speed;
    glViewport(0, 0, width, height);
    glClearColor(0.07f, 0.08f, 0.12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    glUniform1f(glGetUniformLocation(program, "angle"), angle);
    glUniform1f(glGetUniformLocation(program, "aspect"), (float)width / (float)height);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 20, (void *)0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 20, (void *)8);
    glDrawArrays(GL_TRIANGLES, 0, count);
    if (++frames % 30 == 0) {
        jmethodID m = env->GetStaticMethodID(cls ? cls : env->FindClass("com/kalagas/spin/MainActivity"), "onScore", "(IFLjava/lang/String;)Z");
        char text[40];
        snprintf(text, sizeof text, "frame %d", frames);
        jstring s = env->NewStringUTF(text);
        if (!env->CallStaticBooleanMethod(cls ? cls : env->FindClass("com/kalagas/spin/MainActivity"), m, frames, angle, s)) LOG("java said no");
        env->DeleteLocalRef(s);
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_kalagas_spin_MainActivity_onTouch(JNIEnv *, jclass, jint phase, jint finger, jfloat x, jfloat y) {
    if (phase == 0) { speed = -speed; LOG("touch %d at %.0f,%.0f", finger, x, y); }
}
extern "C" JNIEXPORT jstring JNICALL Java_com_kalagas_spin_MainActivity_blend(JNIEnv *env, jclass, jint a, jfloat b, jlong c, jdouble d, jstring s) {
    const char *t = env->GetStringUTFChars(s, nullptr);
    char out[120];
    snprintf(out, sizeof out, "%d %.2f %lld %.3f %s", a, b, (long long)c, d, t);
    env->ReleaseStringUTFChars(s, t);
    return env->NewStringUTF(out);
}
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *v, void *) {
    JNIEnv *env;
    vm = v;
    if (v->GetEnv((void **)&env, JNI_VERSION_1_6) != JNI_OK) return -1;
    static const JNINativeMethod list[] = {{"onSurfaceCreated", "()V", (void *)created}};
    env->RegisterNatives(env->FindClass("com/kalagas/spin/MainActivity"), list, 1);
    return JNI_VERSION_1_6;
}

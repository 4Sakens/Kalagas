// An Android game in the style of big engines: a render thread of its own, worker threads, C++ exceptions, two libraries,
// libraries found by name, and Java called from other threads. It takes the place of libspin.so in spin.apk.
#include <GLES2/gl2.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <dlfcn.h>
#include <future>
#include <jni.h>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "big", __VA_ARGS__)

static JavaVM *vm;
static std::mutex m;
static std::condition_variable wake, done;
static int width, height, frame, drawn;
static float angle;
static std::atomic<int> caught{0};
static int (*add)(int);

static GLuint shader(GLenum kind, const char *src) { GLuint s = glCreateShader(kind); glShaderSource(s, 1, &src, 0); glCompileShader(s); return s; }
static float piece(int part, int frame) {
    try { add(frame % 3 ? part : -1); } catch (std::exception &) { caught++; } catch (...) { caught++; }
    return std::sin(angle + part * 1.5708f) * 0.8f;
}
static void render() {
    JNIEnv *env;
    vm->GetEnv((void **)&env, JNI_VERSION_1_6) == JNI_OK || vm->AttachCurrentThread((void **)&env, 0);
    GLuint p = glCreateProgram(), b;
    glAttachShader(p, shader(GL_VERTEX_SHADER, "attribute vec2 a; varying vec2 v; void main() { v = a; gl_Position = vec4(a, 0.0, 1.0); }"));
    glAttachShader(p, shader(GL_FRAGMENT_SHADER, "precision mediump float; varying vec2 v; void main() { gl_FragColor = vec4(v * 0.5 + 0.5, 0.9, 1.0); }"));
    glBindAttribLocation(p, 0, "a");
    glLinkProgram(p);
    glGenBuffers(1, &b);
    jclass cls = env->FindClass("com/kalagas/spin/MainActivity");
    jmethodID score = env->GetStaticMethodID(cls, "onScore", "(IFLjava/lang/String;)Z");
    for (;;) {
        std::unique_lock<std::mutex> l(m);
        wake.wait(l, [] { return frame != drawn; });
        int now = frame;
        std::vector<std::future<float>> parts; // one thread for each corner, every frame
        for (int i = 0; i < 8; i++) parts.push_back(std::async(std::launch::async, piece, i / 2 + (i % 2), now));
        float points[8];
        for (int i = 0; i < 8; i++) points[i] = parts[i].get();
        glViewport(0, 0, width, height);
        glClearColor(0.1f, 0.1f, 0.2f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(p);
        glBindBuffer(GL_ARRAY_BUFFER, b);
        glBufferData(GL_ARRAY_BUFFER, sizeof points, points, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        if (now % 30 == 0) {
            jstring s = env->NewStringUTF(("caught " + std::to_string(caught.load())).c_str());
            env->CallStaticBooleanMethod(cls, score, now, angle, s);
            env->DeleteLocalRef(s);
        }
        drawn = now;
        l.unlock();
        done.notify_one();
    }
}
static void created(JNIEnv *, jclass) {
    add = (int (*)(int))dlsym(dlopen("libcore.so", RTLD_NOW), "core_add");
    LOG("core %d, error %d", add != 0, glGetError());
    std::thread(render).detach();
}
#define JAVA(type, name) extern "C" JNIEXPORT type JNICALL Java_com_kalagas_spin_MainActivity_##name
JAVA(void, onSurfaceChanged)(JNIEnv *, jclass, jint w, jint h) { std::lock_guard<std::mutex> l(m); width = w; height = h; }
JAVA(void, onDrawFrame)(JNIEnv *, jclass, jfloat dt) {
    std::unique_lock<std::mutex> l(m);
    angle += dt;
    frame++;
    wake.notify_one();
    done.wait(l, [] { return drawn == frame; });
}
JAVA(void, onTouch)(JNIEnv *, jclass, jint phase, jint, jfloat, jfloat) { if (phase == 0) LOG("touch"); }
JAVA(jstring, blend)(JNIEnv *env, jclass, jint, jfloat, jlong, jdouble, jstring s) { return s; }
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *v, void *) {
    JNIEnv *env;
    vm = v;
    v->GetEnv((void **)&env, JNI_VERSION_1_6);
    static const JNINativeMethod list[] = {{"onSurfaceCreated", "()V", (void *)created}};
    env->RegisterNatives(env->FindClass("com/kalagas/spin/MainActivity"), list, 1);
    return JNI_VERSION_1_6;
}

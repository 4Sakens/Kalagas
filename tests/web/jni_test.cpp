// Exercises the JNI bridge the way a game would. Built with emcc and run in Node by tests/test_web_native.py
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <jni.h>
#include <string>

static int failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static jint twice(JNIEnv *, jobject, jint x) { return x * 2; }
extern "C" int c_side(JNIEnv *env);

int main() {
    JavaVM *vm = kalagas_jni_vm();
    JNIEnv *env = nullptr;
    CHECK(vm->GetEnv((void **)&env, JNI_VERSION_1_6) == JNI_OK);

    jclass game = env->FindClass("com/test/Game");
    CHECK(game == env->FindClass("com/test/Game"));
    jmethodID mix = env->GetStaticMethodID(game, "mix", "(IZFDJLjava/lang/String;B)Ljava/lang/String;");
    jstring name = env->NewStringUTF("h\u00e9llo \U0001F600");
    CHECK(env->GetStringLength(name) == 8);
    jstring got = (jstring)env->CallStaticObjectMethod(game, mix, 7, JNI_TRUE, 1.5f, 2.25, (jlong)-5000000000LL, name, -3);
    const char *text = env->GetStringUTFChars(got, nullptr);
    CHECK(text && !strcmp(text, "7|true|1.5|2.25|-5000000000|h\u00e9llo \U0001F600|-3"));
    if (text) env->ReleaseStringUTFChars(got, text);

    jmethodID big = env->GetStaticMethodID(game, "big", "()J");
    CHECK(env->CallStaticLongMethod(game, big) == -9007199254740991LL);
    jmethodID flag = env->GetStaticMethodID(game, "flag", "()Z");
    CHECK(env->CallStaticBooleanMethod(game, flag) == JNI_TRUE);
    jmethodID half = env->GetStaticMethodID(game, "half", "(F)F");
    CHECK(env->CallStaticFloatMethod(game, half, 3.0f) == 1.5f);

    jobject obj = env->NewObject(game, env->GetMethodID(game, "<init>", "()V"));
    CHECK(env->GetObjectClass(obj) == game);
    jobject same = env->CallObjectMethod(obj, env->GetMethodID(game, "self", "()Lcom/test/Game;"));
    CHECK(env->IsSameObject(obj, same));
    jfieldID score = env->GetFieldID(game, "score", "I");
    CHECK(env->GetIntField(obj, score) == 0);
    env->SetIntField(obj, score, 42);
    CHECK(env->GetIntField(obj, score) == 42);
    jfieldID title = env->GetFieldID(game, "title", "Ljava/lang/String;");
    env->SetObjectField(obj, title, name);
    env->SetObjectField(obj, title, name);
    CHECK(env->IsSameObject(env->GetObjectField(obj, title), name));

    jintArray ints = env->NewIntArray(4);
    jint in[] = {1, 2, 3, 4}, out[2];
    env->SetIntArrayRegion(ints, 0, 4, in);
    env->GetIntArrayRegion(ints, 2, 2, out);
    CHECK(out[0] == 3 && out[1] == 4);
    jint *p = env->GetIntArrayElements(ints, nullptr);
    p[0] = 9;
    env->ReleaseIntArrayElements(ints, p, 0);
    env->GetIntArrayRegion(ints, 0, 1, out);
    CHECK(out[0] == 9);
    env->GetIntArrayRegion(ints, 3, 2, out);
    CHECK(env->ExceptionCheck());
    env->ExceptionClear();
    CHECK(!env->ExceptionCheck());

    env->CallStaticVoidMethod(game, env->GetStaticMethodID(game, "boom", "()V"));
    CHECK(env->ExceptionCheck());
    env->ExceptionClear();
    CHECK(env->CallStaticIntMethod(game, env->GetStaticMethodID(game, "absent", "()I")) == 0);

    jobjectArray list = env->NewObjectArray(2, env->FindClass("java/lang/String"), nullptr);
    env->SetObjectArrayElement(list, 1, name);
    CHECK(env->GetArrayLength(list) == 2 && env->GetObjectArrayElement(list, 0) == nullptr);
    CHECK(env->IsSameObject(env->GetObjectArrayElement(list, 1), name));
    jchar wide[] = {'o', 'k', 0xD83D, 0xDE00};
    jstring w = env->NewString(wide, 4);
    CHECK(env->GetStringUTFLength(w) == 6);
    const jchar *back = env->GetStringChars(w, nullptr);
    CHECK(!memcmp(back, wide, sizeof wide));
    env->ReleaseStringChars(w, back);

    JNINativeMethod m[] = {{"twice", "(I)I", (void *)twice}};
    CHECK(env->RegisterNatives(game, m, 1) == JNI_OK);
    auto fn = (decltype(&twice))kalagas_jni_native("com/test/Game", "twice", "(I)I");
    CHECK(fn && fn(env, nullptr, 21) == 42);

    jobject keep = env->NewGlobalRef(env->NewStringUTF("kept"));
    // A global handed back by JavaScript must survive the end of the frame.
    env->CallStaticVoidMethod(game, env->GetStaticMethodID(game, "put", "(Ljava/lang/Object;)V"), keep);
    jobject again = env->CallStaticObjectMethod(game, env->GetStaticMethodID(game, "take", "()Ljava/lang/Object;"));
    CHECK(env->IsSameObject(again, keep));
    env->PushLocalFrame(8);
    for (int i = 0; i < 500; i++) env->DeleteLocalRef(env->NewStringUTF("x"));
    env->PopLocalFrame(nullptr);
    kalagas_jni_frame_end();
    const char *kept = env->GetStringUTFChars((jstring)keep, nullptr);
    CHECK(!strcmp(kept, "kept"));
    env->ReleaseStringUTFChars((jstring)keep, kept);
    env->DeleteGlobalRef(keep);

    CHECK(c_side(env) == 5);

    AAssetManager *mgr = AAssetManager_fromJava(env, nullptr);
    AAsset *a = AAssetManager_open(mgr, "data/hello.txt", AASSET_MODE_BUFFER);
    CHECK(a && AAsset_getLength(a) == 5);
    char buf[8] = {};
    CHECK(AAsset_read(a, buf, 2) == 2 && !strcmp(buf, "he") && AAsset_getRemainingLength(a) == 3);
    CHECK(!memcmp(AAsset_getBuffer(a), "hello", 5));
    CHECK(AAsset_read(a, buf, 8) == 3);
    AAsset_close(a);
    CHECK(!AAssetManager_open(mgr, "data/nope", 0));
    CHECK(!AAssetManager_open(mgr, "data", 0));
    AAssetDir *d = AAssetManager_openDir(mgr, "data");
    const char *first = AAssetDir_getNextFileName(d);
    CHECK(first && !strcmp(first, "hello.txt") && !AAssetDir_getNextFileName(d));
    AAssetDir_close(d);

    printf(failures ? "JNI TEST FAILED\n" : "JNI TEST OK\n");
    return failures;
}

/* JNI for a web port, written for Kalagas. Covers what Android games commonly use.
 * Source-level only: rebuild the game's C or C++ against this header. Compiled .so files cannot use it.
 * Java calls go to Module.java["package/Class.method(signature)"] in index.html. */
#pragma once
#include <stdarg.h>
#include <stdint.h>

typedef uint8_t jboolean;
typedef int8_t jbyte;
typedef uint16_t jchar;
typedef int16_t jshort;
typedef int32_t jint;
typedef int64_t jlong;
typedef float jfloat;
typedef double jdouble;
typedef jint jsize;

#ifdef __cplusplus
class _jobject {};
class _jclass : public _jobject {};
class _jstring : public _jobject {};
class _jthrowable : public _jobject {};
class _jarray : public _jobject {};
class _jobjectArray : public _jarray {};
class _jbooleanArray : public _jarray {};
class _jbyteArray : public _jarray {};
class _jcharArray : public _jarray {};
class _jshortArray : public _jarray {};
class _jintArray : public _jarray {};
class _jlongArray : public _jarray {};
class _jfloatArray : public _jarray {};
class _jdoubleArray : public _jarray {};
typedef _jobject *jobject;
typedef _jclass *jclass;
typedef _jstring *jstring;
typedef _jthrowable *jthrowable;
typedef _jarray *jarray;
typedef _jobjectArray *jobjectArray;
typedef _jbooleanArray *jbooleanArray;
typedef _jbyteArray *jbyteArray;
typedef _jcharArray *jcharArray;
typedef _jshortArray *jshortArray;
typedef _jintArray *jintArray;
typedef _jlongArray *jlongArray;
typedef _jfloatArray *jfloatArray;
typedef _jdoubleArray *jdoubleArray;
#else
typedef void *jobject;
typedef jobject jclass, jstring, jthrowable, jarray, jobjectArray, jbooleanArray, jbyteArray, jcharArray,
    jshortArray, jintArray, jlongArray, jfloatArray, jdoubleArray;
#endif
typedef jobject jweak;
typedef struct _jfieldID *jfieldID;
typedef struct _jmethodID *jmethodID;
typedef union { jboolean z; jbyte b; jchar c; jshort s; jint i; jlong j; jfloat f; jdouble d; jobject l; } jvalue;
typedef enum { JNIInvalidRefType, JNILocalRefType, JNIGlobalRefType, JNIWeakGlobalRefType } jobjectRefType;
typedef struct { const char *name; const char *signature; void *fnPtr; } JNINativeMethod;

#define JNI_FALSE 0
#define JNI_TRUE 1
#define JNI_OK 0
#define JNI_ERR (-1)
#define JNI_EDETACHED (-2)
#define JNI_EVERSION (-3)
#define JNI_COMMIT 1
#define JNI_ABORT 2
#define JNI_VERSION_1_1 0x00010001
#define JNI_VERSION_1_2 0x00010002
#define JNI_VERSION_1_4 0x00010004
#define JNI_VERSION_1_6 0x00010006
#define JNIIMPORT
#define JNIEXPORT __attribute__((visibility("default"), used))
#define JNICALL

struct JNINativeInterface;
struct JNIInvokeInterface;
#ifdef __cplusplus
struct _JNIEnv;
struct _JavaVM;
typedef _JNIEnv JNIEnv;
typedef _JavaVM JavaVM;
#else
typedef const struct JNINativeInterface *JNIEnv;
typedef const struct JNIInvokeInterface *JavaVM;
#endif

/* X(Name, C type, letter in jvalue, signature letter) */
#define KJNI_PRIMITIVES(X) \
    X(Boolean, jboolean, z, 'Z') X(Byte, jbyte, b, 'B') X(Char, jchar, c, 'C') X(Short, jshort, s, 'S') \
    X(Int, jint, i, 'I') X(Long, jlong, j, 'J') X(Float, jfloat, f, 'F') X(Double, jdouble, d, 'D')
#define KJNI_VALUES(X) X(Object, jobject, l, 'L') KJNI_PRIMITIVES(X)

/* X(return type, name, (parameters)) for everything that is not typed or variadic */
#define KJNI_PLAIN(X) \
    X(jint, GetVersion, (JNIEnv *env)) \
    X(jclass, FindClass, (JNIEnv *env, const char *name)) \
    X(jthrowable, ExceptionOccurred, (JNIEnv *env)) \
    X(jboolean, ExceptionCheck, (JNIEnv *env)) \
    X(jint, ThrowNew, (JNIEnv *env, jclass cls, const char *msg)) \
    X(jobject, NewGlobalRef, (JNIEnv *env, jobject o)) \
    X(jobject, NewLocalRef, (JNIEnv *env, jobject o)) \
    X(jweak, NewWeakGlobalRef, (JNIEnv *env, jobject o)) \
    X(jboolean, IsSameObject, (JNIEnv *env, jobject a, jobject b)) \
    X(jint, PushLocalFrame, (JNIEnv *env, jint n)) \
    X(jobject, PopLocalFrame, (JNIEnv *env, jobject keep)) \
    X(jint, EnsureLocalCapacity, (JNIEnv *env, jint n)) \
    X(jclass, GetObjectClass, (JNIEnv *env, jobject o)) \
    X(jboolean, IsInstanceOf, (JNIEnv *env, jobject o, jclass cls)) \
    X(jobject, AllocObject, (JNIEnv *env, jclass cls)) \
    X(jmethodID, GetMethodID, (JNIEnv *env, jclass cls, const char *name, const char *sig)) \
    X(jmethodID, GetStaticMethodID, (JNIEnv *env, jclass cls, const char *name, const char *sig)) \
    X(jfieldID, GetFieldID, (JNIEnv *env, jclass cls, const char *name, const char *sig)) \
    X(jfieldID, GetStaticFieldID, (JNIEnv *env, jclass cls, const char *name, const char *sig)) \
    X(jstring, NewStringUTF, (JNIEnv *env, const char *s)) \
    X(jstring, NewString, (JNIEnv *env, const jchar *s, jsize n)) \
    X(jsize, GetStringLength, (JNIEnv *env, jstring s)) \
    X(jsize, GetStringUTFLength, (JNIEnv *env, jstring s)) \
    X(const char *, GetStringUTFChars, (JNIEnv *env, jstring s, jboolean *copy)) \
    X(const jchar *, GetStringChars, (JNIEnv *env, jstring s, jboolean *copy)) \
    X(jsize, GetArrayLength, (JNIEnv *env, jarray a)) \
    X(jobjectArray, NewObjectArray, (JNIEnv *env, jsize n, jclass cls, jobject init)) \
    X(jobject, GetObjectArrayElement, (JNIEnv *env, jobjectArray a, jsize i)) \
    X(void *, GetPrimitiveArrayCritical, (JNIEnv *env, jarray a, jboolean *copy)) \
    X(jint, RegisterNatives, (JNIEnv *env, jclass cls, const JNINativeMethod *m, jint n)) \
    X(jint, UnregisterNatives, (JNIEnv *env, jclass cls)) \
    X(jint, MonitorEnter, (JNIEnv *env, jobject o)) \
    X(jint, MonitorExit, (JNIEnv *env, jobject o)) \
    X(jint, GetJavaVM, (JNIEnv *env, JavaVM **vm)) \
    X(jobject, NewDirectByteBuffer, (JNIEnv *env, void *p, jlong n)) \
    X(void *, GetDirectBufferAddress, (JNIEnv *env, jobject b)) \
    X(jlong, GetDirectBufferCapacity, (JNIEnv *env, jobject b))
#define KJNI_PLAIN_VOID(X) \
    X(ExceptionDescribe, (JNIEnv *env)) \
    X(ExceptionClear, (JNIEnv *env)) \
    X(FatalError, (JNIEnv *env, const char *msg)) \
    X(DeleteGlobalRef, (JNIEnv *env, jobject o)) \
    X(DeleteLocalRef, (JNIEnv *env, jobject o)) \
    X(DeleteWeakGlobalRef, (JNIEnv *env, jweak o)) \
    X(ReleaseStringUTFChars, (JNIEnv *env, jstring s, const char *p)) \
    X(ReleaseStringChars, (JNIEnv *env, jstring s, const jchar *p)) \
    X(GetStringUTFRegion, (JNIEnv *env, jstring s, jsize at, jsize n, char *out)) \
    X(SetObjectArrayElement, (JNIEnv *env, jobjectArray a, jsize i, jobject v)) \
    X(ReleasePrimitiveArrayCritical, (JNIEnv *env, jarray a, void *p, jint mode))

#ifdef __cplusplus
extern "C" {
#endif
struct JNINativeInterface {
#define X(R, N, P) R (*N) P;
    KJNI_PLAIN(X)
#undef X
#define X(N, P) void (*N) P;
    KJNI_PLAIN_VOID(X)
#undef X
    jobject (*NewObject)(JNIEnv *, jclass, jmethodID, ...);
    jobject (*NewObjectV)(JNIEnv *, jclass, jmethodID, va_list);
    jobject (*NewObjectA)(JNIEnv *, jclass, jmethodID, const jvalue *);
    void (*CallVoidMethod)(JNIEnv *, jobject, jmethodID, ...);
    void (*CallVoidMethodV)(JNIEnv *, jobject, jmethodID, va_list);
    void (*CallVoidMethodA)(JNIEnv *, jobject, jmethodID, const jvalue *);
    void (*CallStaticVoidMethod)(JNIEnv *, jclass, jmethodID, ...);
    void (*CallStaticVoidMethodV)(JNIEnv *, jclass, jmethodID, va_list);
    void (*CallStaticVoidMethodA)(JNIEnv *, jclass, jmethodID, const jvalue *);
#define X(N, T, L, S) \
    T (*Call##N##Method)(JNIEnv *, jobject, jmethodID, ...); \
    T (*Call##N##MethodV)(JNIEnv *, jobject, jmethodID, va_list); \
    T (*Call##N##MethodA)(JNIEnv *, jobject, jmethodID, const jvalue *); \
    T (*CallStatic##N##Method)(JNIEnv *, jclass, jmethodID, ...); \
    T (*CallStatic##N##MethodV)(JNIEnv *, jclass, jmethodID, va_list); \
    T (*CallStatic##N##MethodA)(JNIEnv *, jclass, jmethodID, const jvalue *); \
    T (*Get##N##Field)(JNIEnv *, jobject, jfieldID); \
    void (*Set##N##Field)(JNIEnv *, jobject, jfieldID, T); \
    T (*GetStatic##N##Field)(JNIEnv *, jclass, jfieldID); \
    void (*SetStatic##N##Field)(JNIEnv *, jclass, jfieldID, T);
    KJNI_VALUES(X)
#undef X
#define X(N, T, L, S) \
    T##Array (*New##N##Array)(JNIEnv *, jsize); \
    T *(*Get##N##ArrayElements)(JNIEnv *, T##Array, jboolean *); \
    void (*Release##N##ArrayElements)(JNIEnv *, T##Array, T *, jint); \
    void (*Get##N##ArrayRegion)(JNIEnv *, T##Array, jsize, jsize, T *); \
    void (*Set##N##ArrayRegion)(JNIEnv *, T##Array, jsize, jsize, const T *);
    KJNI_PRIMITIVES(X)
#undef X
};
struct JNIInvokeInterface {
    jint (*DestroyJavaVM)(JavaVM *);
    jint (*AttachCurrentThread)(JavaVM *, JNIEnv **, void *);
    jint (*DetachCurrentThread)(JavaVM *);
    jint (*GetEnv)(JavaVM *, void **, jint);
    jint (*AttachCurrentThreadAsDaemon)(JavaVM *, JNIEnv **, void *);
};

/* Kalagas entry points for your main loop */
JNIEnv *kalagas_jni_env(void);
JavaVM *kalagas_jni_vm(void);
/* Frees the local references made since the last call. Call it once per frame, outside native methods. */
void kalagas_jni_frame_end(void);
/* A function given to RegisterNatives, or NULL. */
void *kalagas_jni_native(const char *class_name, const char *name, const char *signature);
/* The signature behind a method id, and how many arguments a signature has. */
const char *kalagas_jni_signature(jmethodID id);
int kalagas_jni_arg_count(const char *signature);
#ifdef __cplusplus
}

struct _JavaVM {
    const JNIInvokeInterface *functions;
    jint DestroyJavaVM() { return functions->DestroyJavaVM(this); }
    jint AttachCurrentThread(JNIEnv **e, void *a) { return functions->AttachCurrentThread(this, e, a); }
    jint AttachCurrentThreadAsDaemon(JNIEnv **e, void *a) { return functions->AttachCurrentThreadAsDaemon(this, e, a); }
    jint DetachCurrentThread() { return functions->DetachCurrentThread(this); }
    jint GetEnv(void **e, jint v) { return functions->GetEnv(this, e, v); }
};

#define KJNI_VA(T, CALL) va_list ap; va_start(ap, m); T r = functions->CALL(this, o, m, ap); va_end(ap); return r;
struct _JNIEnv {
    const JNINativeInterface *functions;
    jint GetVersion() { return functions->GetVersion(this); }
    jclass FindClass(const char *n) { return functions->FindClass(this, n); }
    jthrowable ExceptionOccurred() { return functions->ExceptionOccurred(this); }
    jboolean ExceptionCheck() { return functions->ExceptionCheck(this); }
    void ExceptionDescribe() { functions->ExceptionDescribe(this); }
    void ExceptionClear() { functions->ExceptionClear(this); }
    void FatalError(const char *m) { functions->FatalError(this, m); }
    jint ThrowNew(jclass c, const char *m) { return functions->ThrowNew(this, c, m); }
    jobject NewGlobalRef(jobject o) { return functions->NewGlobalRef(this, o); }
    jobject NewLocalRef(jobject o) { return functions->NewLocalRef(this, o); }
    jweak NewWeakGlobalRef(jobject o) { return functions->NewWeakGlobalRef(this, o); }
    void DeleteGlobalRef(jobject o) { functions->DeleteGlobalRef(this, o); }
    void DeleteLocalRef(jobject o) { functions->DeleteLocalRef(this, o); }
    void DeleteWeakGlobalRef(jweak o) { functions->DeleteWeakGlobalRef(this, o); }
    jboolean IsSameObject(jobject a, jobject b) { return functions->IsSameObject(this, a, b); }
    jint PushLocalFrame(jint n) { return functions->PushLocalFrame(this, n); }
    jobject PopLocalFrame(jobject k) { return functions->PopLocalFrame(this, k); }
    jint EnsureLocalCapacity(jint n) { return functions->EnsureLocalCapacity(this, n); }
    jclass GetObjectClass(jobject o) { return functions->GetObjectClass(this, o); }
    jboolean IsInstanceOf(jobject o, jclass c) { return functions->IsInstanceOf(this, o, c); }
    jobject AllocObject(jclass c) { return functions->AllocObject(this, c); }
    jmethodID GetMethodID(jclass c, const char *n, const char *s) { return functions->GetMethodID(this, c, n, s); }
    jmethodID GetStaticMethodID(jclass c, const char *n, const char *s) { return functions->GetStaticMethodID(this, c, n, s); }
    jfieldID GetFieldID(jclass c, const char *n, const char *s) { return functions->GetFieldID(this, c, n, s); }
    jfieldID GetStaticFieldID(jclass c, const char *n, const char *s) { return functions->GetStaticFieldID(this, c, n, s); }
    jstring NewStringUTF(const char *s) { return functions->NewStringUTF(this, s); }
    jstring NewString(const jchar *s, jsize n) { return functions->NewString(this, s, n); }
    jsize GetStringLength(jstring s) { return functions->GetStringLength(this, s); }
    jsize GetStringUTFLength(jstring s) { return functions->GetStringUTFLength(this, s); }
    const char *GetStringUTFChars(jstring s, jboolean *c) { return functions->GetStringUTFChars(this, s, c); }
    void ReleaseStringUTFChars(jstring s, const char *p) { functions->ReleaseStringUTFChars(this, s, p); }
    const jchar *GetStringChars(jstring s, jboolean *c) { return functions->GetStringChars(this, s, c); }
    void ReleaseStringChars(jstring s, const jchar *p) { functions->ReleaseStringChars(this, s, p); }
    void GetStringUTFRegion(jstring s, jsize a, jsize n, char *o) { functions->GetStringUTFRegion(this, s, a, n, o); }
    jsize GetArrayLength(jarray a) { return functions->GetArrayLength(this, a); }
    jobjectArray NewObjectArray(jsize n, jclass c, jobject i) { return functions->NewObjectArray(this, n, c, i); }
    jobject GetObjectArrayElement(jobjectArray a, jsize i) { return functions->GetObjectArrayElement(this, a, i); }
    void SetObjectArrayElement(jobjectArray a, jsize i, jobject v) { functions->SetObjectArrayElement(this, a, i, v); }
    void *GetPrimitiveArrayCritical(jarray a, jboolean *c) { return functions->GetPrimitiveArrayCritical(this, a, c); }
    void ReleasePrimitiveArrayCritical(jarray a, void *p, jint m) { functions->ReleasePrimitiveArrayCritical(this, a, p, m); }
    jint RegisterNatives(jclass c, const JNINativeMethod *m, jint n) { return functions->RegisterNatives(this, c, m, n); }
    jint UnregisterNatives(jclass c) { return functions->UnregisterNatives(this, c); }
    jint MonitorEnter(jobject o) { return functions->MonitorEnter(this, o); }
    jint MonitorExit(jobject o) { return functions->MonitorExit(this, o); }
    jint GetJavaVM(JavaVM **v) { return functions->GetJavaVM(this, v); }
    jobject NewDirectByteBuffer(void *p, jlong n) { return functions->NewDirectByteBuffer(this, p, n); }
    void *GetDirectBufferAddress(jobject b) { return functions->GetDirectBufferAddress(this, b); }
    jlong GetDirectBufferCapacity(jobject b) { return functions->GetDirectBufferCapacity(this, b); }
    jobject NewObject(jclass o, jmethodID m, ...) { KJNI_VA(jobject, NewObjectV) }
    jobject NewObjectV(jclass o, jmethodID m, va_list ap) { return functions->NewObjectV(this, o, m, ap); }
    jobject NewObjectA(jclass o, jmethodID m, const jvalue *a) { return functions->NewObjectA(this, o, m, a); }
    void CallVoidMethod(jobject o, jmethodID m, ...) { va_list ap; va_start(ap, m); functions->CallVoidMethodV(this, o, m, ap); va_end(ap); }
    void CallVoidMethodV(jobject o, jmethodID m, va_list ap) { functions->CallVoidMethodV(this, o, m, ap); }
    void CallVoidMethodA(jobject o, jmethodID m, const jvalue *a) { functions->CallVoidMethodA(this, o, m, a); }
    void CallStaticVoidMethod(jclass o, jmethodID m, ...) { va_list ap; va_start(ap, m); functions->CallStaticVoidMethodV(this, o, m, ap); va_end(ap); }
    void CallStaticVoidMethodV(jclass o, jmethodID m, va_list ap) { functions->CallStaticVoidMethodV(this, o, m, ap); }
    void CallStaticVoidMethodA(jclass o, jmethodID m, const jvalue *a) { functions->CallStaticVoidMethodA(this, o, m, a); }
#define X(N, T, L, S) \
    T Call##N##Method(jobject o, jmethodID m, ...) { KJNI_VA(T, Call##N##MethodV) } \
    T Call##N##MethodV(jobject o, jmethodID m, va_list ap) { return functions->Call##N##MethodV(this, o, m, ap); } \
    T Call##N##MethodA(jobject o, jmethodID m, const jvalue *a) { return functions->Call##N##MethodA(this, o, m, a); } \
    T CallStatic##N##Method(jclass o, jmethodID m, ...) { KJNI_VA(T, CallStatic##N##MethodV) } \
    T CallStatic##N##MethodV(jclass o, jmethodID m, va_list ap) { return functions->CallStatic##N##MethodV(this, o, m, ap); } \
    T CallStatic##N##MethodA(jclass o, jmethodID m, const jvalue *a) { return functions->CallStatic##N##MethodA(this, o, m, a); } \
    T Get##N##Field(jobject o, jfieldID f) { return functions->Get##N##Field(this, o, f); } \
    void Set##N##Field(jobject o, jfieldID f, T v) { functions->Set##N##Field(this, o, f, v); } \
    T GetStatic##N##Field(jclass o, jfieldID f) { return functions->GetStatic##N##Field(this, o, f); } \
    void SetStatic##N##Field(jclass o, jfieldID f, T v) { functions->SetStatic##N##Field(this, o, f, v); }
    KJNI_VALUES(X)
#undef X
#define X(N, T, L, S) \
    T##Array New##N##Array(jsize n) { return functions->New##N##Array(this, n); } \
    T *Get##N##ArrayElements(T##Array a, jboolean *c) { return functions->Get##N##ArrayElements(this, a, c); } \
    void Release##N##ArrayElements(T##Array a, T *p, jint m) { functions->Release##N##ArrayElements(this, a, p, m); } \
    void Get##N##ArrayRegion(T##Array a, jsize i, jsize n, T *o) { functions->Get##N##ArrayRegion(this, a, i, n, o); } \
    void Set##N##ArrayRegion(T##Array a, jsize i, jsize n, const T *v) { functions->Set##N##ArrayRegion(this, a, i, n, v); }
    KJNI_PRIMITIVES(X)
#undef X
};
#undef KJNI_VA
#endif

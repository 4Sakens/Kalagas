/* Gives a lifted library the JNIEnv it expects (ARM64 layout) on top of the bridge in kalagas_jni.c. */
#include "kl_jni.h"
#include <jni.h>
#include <stdio.h>

#define SLOTS 256
static uint64_t env_table[SLOTS], vm_table[8], guest_env, guest_vm;
static JNIEnv *env;

#define X(n) (c->x[n])
#define O(n) ((jobject)(uintptr_t)c->x[n])
#define P(n) ((void *)(uintptr_t)c->x[n])
#define RET(v) (c->x[0] = (uint64_t)(v))
#define J (*env)

/* Collect call arguments by signature: from registers, a va_list, or a jvalue array. */
static void arguments(Cpu *c, const char *sig, int mode, jvalue *out) {
    if (mode == 2) { memcpy(out, P(3), 8 * (size_t)kalagas_jni_arg_count(sig)); return; }
    KlArgs a = mode ? kl_va_list(c, X(3)) : kl_varargs(c, 3);
    for (const char *p = sig + 1; *p && *p != ')'; out++) {
        memset(out, 0, sizeof *out);
        switch (*p) {
            case 'F': out->f = (jfloat)kl_next_double(&a); break;
            case 'D': out->d = kl_next_double(&a); break;
            case 'J': out->j = (jlong)kl_next(&a, 0); break;
            case 'Z': out->z = kl_next(&a, 0) & 1; break;
            case 'B': out->b = (jbyte)kl_next(&a, 0); break;
            case 'C': out->c = (jchar)kl_next(&a, 0); break;
            case 'S': out->s = (jshort)kl_next(&a, 0); break;
            case 'I': out->i = (jint)kl_next(&a, 0); break;
            default: out->l = (jobject)(uintptr_t)kl_next(&a, 0);
        }
        while (*p == '[') p++;
        if (*p == 'L') while (*p && *p != ';') p++;
        if (*p) p++;
    }
}
static void give_float(Cpu *c, float v) { c->v[0] = k_vd(k_from32(v)); }
static void give_double(Cpu *c, double v) { c->v[0] = k_vd(k_from64(v)); }

/* type: 0 object, 1 boolean, 2 byte, 3 char, 4 short, 5 int, 6 long, 7 float, 8 double, 9 void */
static void method(Cpu *c, int type, int mode, int is_static) {
    jobject o = O(1);
    jmethodID m = P(2);
    const char *sig = kalagas_jni_signature(m);
    jvalue a[64];
    if (!sig) { fputs("Kalagas: the library called a Java method it never found\n", stderr); RET(0); return; }
    arguments(c, sig, mode, a);
#define CALL(N) (is_static ? J->CallStatic##N##MethodA(env, o, m, a) : J->Call##N##MethodA(env, o, m, a))
    switch (type) {
        case 0: RET((uintptr_t)CALL(Object)); break;
        case 1: RET(CALL(Boolean)); break;
        case 2: RET((uint32_t)CALL(Byte)); break;
        case 3: RET(CALL(Char)); break;
        case 4: RET((uint32_t)CALL(Short)); break;
        case 5: RET((uint32_t)CALL(Int)); break;
        case 6: RET(CALL(Long)); break;
        case 7: give_float(c, CALL(Float)); break;
        case 8: give_double(c, CALL(Double)); break;
        default: if (is_static) J->CallStaticVoidMethodA(env, o, m, a); else J->CallVoidMethodA(env, o, m, a);
    }
}
static void field(Cpu *c, int type, int set, int is_static) {
    jobject o = O(1);
    jfieldID f = P(2);
#define F(N, get, in) if (set) { if (is_static) J->SetStatic##N##Field(env, o, f, in); else J->Set##N##Field(env, o, f, in); } \
        else get(is_static ? J->GetStatic##N##Field(env, o, f) : J->Get##N##Field(env, o, f)); break
#define GET_O(v) RET((uintptr_t)(v))
#define GET_I(v) RET((uint32_t)(v))
#define GET_F(v) give_float(c, v)
#define GET_D(v) give_double(c, v)
    switch (type) {
        case 0: F(Object, GET_O, O(3));
        case 1: F(Boolean, GET_I, X(3) & 1);
        case 2: F(Byte, GET_I, (jbyte)X(3));
        case 3: F(Char, GET_I, (jchar)X(3));
        case 4: F(Short, GET_I, (jshort)X(3));
        case 5: F(Int, GET_I, (jint)X(3));
        case 6: F(Long, RET, (jlong)X(3));
        case 7: F(Float, GET_F, c->v[0].f[0]);
        case 8: F(Double, GET_D, c->v[0].g[0]);
    }
}
static void arrays(Cpu *c, unsigned what, unsigned type) {
    jarray a = O(1);
    jsize i = (jsize)X(2), n = (jsize)X(3);
#define T(N) switch (what) { \
        case 0: RET((uintptr_t)J->New##N##Array(env, (jsize)X(1))); break; \
        case 1: RET((uintptr_t)J->Get##N##ArrayElements(env, a, P(2))); break; \
        case 2: J->Release##N##ArrayElements(env, a, P(2), (jint)X(3)); break; \
        case 3: J->Get##N##ArrayRegion(env, a, i, n, P(4)); break; \
        default: J->Set##N##ArrayRegion(env, a, i, n, P(4)); } break
    switch (type) { case 0: T(Boolean); case 1: T(Byte); case 2: T(Char); case 3: T(Short); case 4: T(Int); case 5: T(Long); case 6: T(Float); default: T(Double); }
}

/* Slot numbers come from the JNI specification. */
static void dispatch(Cpu *c, unsigned n);
#ifdef __EMSCRIPTEN_PTHREADS__
#include <emscripten/threading.h>
static void there(int c, int n) { dispatch((Cpu *)c, (unsigned)n); }
#endif
static void dispatch(Cpu *c, unsigned n) {
#ifdef __EMSCRIPTEN_PTHREADS__
    if (!emscripten_is_main_runtime_thread()) { /* the Java side is JavaScript on the page's main thread */
        emscripten_sync_run_in_main_runtime_thread(EM_FUNC_SIG_VII, there, (int)c, (int)n);
        return;
    }
#endif
    if (n >= SLOTS) { /* JavaVM */
        n -= SLOTS;
        if (n == 4 || n == 6 || n == 7) k_w64(X(1), guest_env);
        RET(0);
        return;
    }
    if (n >= 34 && n <= 63) { method(c, (int)(n - 34) / 3, (int)(n - 34) % 3, 0); return; }
    if (n >= 64 && n <= 93) { /* CallNonvirtual: drop the class argument; there is no class hierarchy here */
        fputs("Kalagas: CallNonvirtual methods are not supported yet\n", stderr); RET(0); return; }
    if (n >= 95 && n <= 112) { field(c, (int)(n - 95) % 9, n >= 104, 0); return; }
    if (n >= 114 && n <= 143) { method(c, (int)(n - 114) / 3, (int)(n - 114) % 3, 1); return; }
    if (n >= 145 && n <= 162) { field(c, (int)(n - 145) % 9, n >= 154, 1); return; }
    if (n >= 175 && n <= 214) { arrays(c, (n - 175) / 8, (n - 175) % 8); return; }
    switch (n) {
        case 4: RET(JNI_VERSION_1_6); break;
        case 6: RET((uintptr_t)J->FindClass(env, P(1))); break;
        case 13: J->ThrowNew(env, 0, "thrown by the library"); RET(0); break;
        case 14: RET((uint32_t)J->ThrowNew(env, O(1), P(2))); break;
        case 15: RET((uintptr_t)J->ExceptionOccurred(env)); break;
        case 16: J->ExceptionDescribe(env); break;
        case 17: J->ExceptionClear(env); break;
        case 18: J->FatalError(env, P(1)); break;
        case 19: RET((uint32_t)J->PushLocalFrame(env, (jint)X(1))); break;
        case 20: RET((uintptr_t)J->PopLocalFrame(env, O(1))); break;
        case 21: RET((uintptr_t)J->NewGlobalRef(env, O(1))); break;
        case 22: J->DeleteGlobalRef(env, O(1)); break;
        case 23: J->DeleteLocalRef(env, O(1)); break;
        case 24: RET(J->IsSameObject(env, O(1), O(2))); break;
        case 25: RET((uintptr_t)J->NewLocalRef(env, O(1))); break;
        case 26: RET(0); break;
        case 27: RET((uintptr_t)J->AllocObject(env, O(1))); break;
        case 28: case 29: case 30: {
            jvalue a[64];
            const char *sig = kalagas_jni_signature(P(2));
            if (!sig) { RET(0); break; }
            arguments(c, sig, (int)n - 28, a);
            RET((uintptr_t)J->NewObjectA(env, O(1), P(2), a));
            break;
        }
        case 31: RET((uintptr_t)J->GetObjectClass(env, O(1))); break;
        case 32: RET(J->IsInstanceOf(env, O(1), O(2))); break;
        case 33: RET((uintptr_t)J->GetMethodID(env, O(1), P(2), P(3))); break;
        case 94: RET((uintptr_t)J->GetFieldID(env, O(1), P(2), P(3))); break;
        case 113: RET((uintptr_t)J->GetStaticMethodID(env, O(1), P(2), P(3))); break;
        case 144: RET((uintptr_t)J->GetStaticFieldID(env, O(1), P(2), P(3))); break;
        case 163: RET((uintptr_t)J->NewString(env, P(1), (jsize)X(2))); break;
        case 164: RET((uint32_t)J->GetStringLength(env, O(1))); break;
        case 165: case 224: RET((uintptr_t)J->GetStringChars(env, O(1), P(2))); break;
        case 166: case 225: J->ReleaseStringChars(env, O(1), P(2)); break;
        case 167: RET((uintptr_t)J->NewStringUTF(env, P(1))); break;
        case 168: RET((uint32_t)J->GetStringUTFLength(env, O(1))); break;
        case 169: RET((uintptr_t)J->GetStringUTFChars(env, O(1), P(2))); break;
        case 170: J->ReleaseStringUTFChars(env, O(1), P(2)); break;
        case 171: RET((uint32_t)J->GetArrayLength(env, O(1))); break;
        case 172: RET((uintptr_t)J->NewObjectArray(env, (jsize)X(1), O(2), O(3))); break;
        case 173: RET((uintptr_t)J->GetObjectArrayElement(env, O(1), (jsize)X(2))); break;
        case 174: J->SetObjectArrayElement(env, O(1), (jsize)X(2), O(3)); break;
        case 215: { /* 24-byte entries: name, signature, function */
            jint count = (jint)X(3);
            jclass cls = O(1);
            uint64_t at = X(2);
            for (jint i = 0; i < count; i++, at += 24) {
                JNINativeMethod m = { (const char *)(uintptr_t)k_r64(at), (const char *)(uintptr_t)k_r64(at + 8), (void *)(uintptr_t)k_r64(at + 16) };
                J->RegisterNatives(env, cls, &m, 1);
            }
            RET(0);
            break;
        }
        case 216: case 217: case 218: RET(0); break;
        case 219: k_w64(X(1), guest_vm); RET(0); break;
        case 221: J->GetStringUTFRegion(env, O(1), (jsize)X(2), (jsize)X(3), P(4)); break;
        case 222: RET((uintptr_t)J->GetPrimitiveArrayCritical(env, O(1), P(2))); break;
        case 223: J->ReleasePrimitiveArrayCritical(env, O(1), P(2), (jint)X(3)); break;
        case 226: RET((uintptr_t)J->NewWeakGlobalRef(env, O(1))); break;
        case 227: J->DeleteWeakGlobalRef(env, O(1)); break;
        case 228: RET(J->ExceptionCheck(env)); break;
        case 229: RET((uintptr_t)J->NewDirectByteBuffer(env, P(1), (jlong)X(2))); break;
        case 230: RET((uintptr_t)J->GetDirectBufferAddress(env, O(1))); break;
        case 231: RET(J->GetDirectBufferCapacity(env, O(1))); break;
        default: fprintf(stderr, "Kalagas: JNI function %u is not supported yet\n", n); RET(0);
    }
}

int kl_jni_start(const char *folder, const char *const *libraries) {
    static uint64_t code[SLOTS + 8]; /* addresses that mean "JNI function n" */
    if (env) return 1;
    env = kalagas_jni_env();
    for (unsigned i = 0; i < SLOTS; i++) env_table[i] = (uintptr_t)&code[i];
    for (unsigned i = 0; i < 8; i++) vm_table[i] = (uintptr_t)&code[SLOTS + i];
    guest_env = (uintptr_t)env_table;   /* a JNIEnv* points at a pointer to the table */
    guest_vm = (uintptr_t)vm_table;
    static uint64_t env_object, vm_object;
    env_object = guest_env;
    vm_object = guest_vm;
    guest_env = (uintptr_t)&env_object;
    guest_vm = (uintptr_t)&vm_object;
    kl_set_jni((uintptr_t)code, SLOTS + 8, dispatch);
    if (!kl_load(folder)) return 0;
    for (; *libraries; libraries++) {
        int m = 0;
        while ((unsigned)m < kl_module_count && strcmp(kl_modules[m].name, *libraries)) m++;
        uint64_t f = (unsigned)m < kl_module_count ? kl_find(m, "JNI_OnLoad") : 0;
        if (!f) continue;
        kl_cpu.x[0] = guest_vm;
        kl_cpu.x[1] = 0;
        kl_invoke(f);
    }
    return 1;
}
int kl_jni_invoke(uint64_t *cache, const char *symbol, const char *long_symbol, const char *cls, const char *name, const char *sig) {
    if (!*cache) {
        *cache = kl_export(symbol);
        if (!*cache) *cache = kl_export(long_symbol);
        if (!*cache) *cache = (uintptr_t)kalagas_jni_native(cls, name, sig);
        if (!*cache) {
            fprintf(stderr, "Kalagas: the library has no code for %s.%s%s\n", cls, name, sig);
            *cache = 1;
        }
    }
    if (*cache == 1) { kl_cpu.x[0] = 0; kl_cpu.v[0] = k_vd(0); return 0; }
    kl_cpu.x[0] = guest_env;
    kl_invoke(*cache);
    return 1;
}

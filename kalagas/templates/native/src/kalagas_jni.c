/* The runtime behind include/jni.h. Single-threaded: call it from the main thread only. */
#include <emscripten.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum Kind { K_OBJECT, K_CLASS, K_STRING, K_ARRAY, K_BUFFER };
typedef struct Field { const struct Member *id; jvalue v; struct Field *next; } Field;
typedef struct Obj {
    int refs;
    enum Kind kind;
    struct Obj *cls;   /* K_OBJECT */
    char type;         /* K_ARRAY: signature letter */
    jlong n;           /* array length, buffer size or UTF-8 length */
    void *data;        /* array items, UTF-8 text, class name or buffer address */
    jchar *wide;       /* K_STRING: UTF-16 copy, made on demand */
    Field *fields;
    struct Obj *next;  /* class list */
} Obj;
typedef struct Member { Obj *cls; char *name, *sig; int is_static; struct Member *next; } Member;
typedef struct Native { Obj *cls; char *name, *sig; void *fn; struct Native *next; } Native;

static const struct JNINativeInterface table;
static const struct JNIInvokeInterface vm_table;
static struct { const struct JNINativeInterface *f; } env_instance = { &table };
static struct { const struct JNIInvokeInterface *f; } vm_instance = { &vm_table };
static Obj *classes;
static Member *members;
static Native *natives;
static Obj **locals;
static int n_locals, cap_locals, frames[64], n_frames;
static char *pending; /* message of the pending Java exception */

JNIEnv *kalagas_jni_env(void) { return (JNIEnv *)&env_instance; }
JavaVM *kalagas_jni_vm(void) { return (JavaVM *)&vm_instance; }

static void *xalloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) { fputs("Kalagas JNI: out of memory\n", stderr); abort(); }
    return p;
}
static char *copy(const char *s) { char *p = xalloc(strlen(s) + 1); return strcpy(p, s); }
static size_t item_size(char t) {
    switch (t) { case 'Z': case 'B': return 1; case 'C': case 'S': return 2; case 'J': case 'D': return 8; default: return 4; }
}
static void unref(Obj *o) {
    if (!o || o->kind == K_CLASS || --o->refs > 0) return;
    if (o->kind == K_ARRAY && o->type == 'L')
        for (jlong i = 0; i < o->n; i++) unref(((Obj **)o->data)[i]);
    for (Field *f = o->fields, *next; f; f = next) {
        next = f->next;
        if (f->id->sig[0] == 'L' || f->id->sig[0] == '[') unref(f->v.l);
        free(f);
    }
    if (o->kind != K_BUFFER) free(o->data);
    free(o->wide);
    free(o);
}
static jobject local(Obj *o) { /* takes over one reference */
    if (!o || o->kind == K_CLASS) return (jobject)o;
    if (n_locals == cap_locals) {
        cap_locals = cap_locals ? cap_locals * 2 : 64;
        locals = realloc(locals, cap_locals * sizeof *locals);
        if (!locals) abort();
    }
    locals[n_locals++] = o;
    return (jobject)o;
}
static Obj *ref(jobject o) { if (o) ((Obj *)o)->refs++; return (Obj *)o; }
static Obj *make(enum Kind kind) { Obj *o = xalloc(sizeof *o); o->kind = kind; o->refs = 1; return o; }
static void drop_locals(int keep) { while (n_locals > keep) unref(locals[--n_locals]); }
void kalagas_jni_frame_end(void) { if (!n_frames) drop_locals(0); }

static void raise_error(const char *msg) { free(pending); pending = copy(msg); fprintf(stderr, "Java exception: %s\n", msg); }

static Obj *class_named(const char *name) {
    for (Obj *c = classes; c; c = c->next) if (!strcmp(c->data, name)) return c;
    Obj *c = make(K_CLASS);
    c->data = copy(name);
    c->next = classes;
    return classes = c;
}
static Member *member(jclass cls, const char *name, const char *sig, int is_static) {
    for (Member *m = members; m; m = m->next)
        if (m->cls == (Obj *)cls && m->is_static == is_static && !strcmp(m->name, name) && !strcmp(m->sig, sig)) return m;
    Member *m = xalloc(sizeof *m);
    *m = (Member){ (Obj *)cls, copy(name), copy(sig), is_static, members };
    return members = m;
}

/* ---- strings ---- */
static Obj *string_from(const char *s) {
    Obj *o = make(K_STRING);
    o->data = copy(s);
    o->n = strlen(s);
    return o;
}
static jsize utf16(const char *s, jchar *out) {
    const unsigned char *p = (const unsigned char *)s;
    jsize n = 0;
    while (*p) {
        uint32_t c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3F >> more;
        while (more-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
        if (c >= 0x10000) {
            if (out) { out[n] = 0xD800 + ((c - 0x10000) >> 10); out[n + 1] = 0xDC00 + ((c - 0x10000) & 0x3FF); }
            n += 2;
        } else {
            if (out) out[n] = c;
            n++;
        }
    }
    return n;
}
static char *utf8(const jchar *s, jsize n) {
    unsigned char *out = xalloc(n * 3 + 1), *p = out;
    for (jsize i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) *p++ = c;
        else if (c < 0x800) { *p++ = 0xC0 | c >> 6; *p++ = 0x80 | (c & 0x3F); }
        else if (c < 0x10000) { *p++ = 0xE0 | c >> 12; *p++ = 0x80 | (c >> 6 & 0x3F); *p++ = 0x80 | (c & 0x3F); }
        else { *p++ = 0xF0 | c >> 18; *p++ = 0x80 | (c >> 12 & 0x3F); *p++ = 0x80 | (c >> 6 & 0x3F); *p++ = 0x80 | (c & 0x3F); }
    }
    return (char *)out;
}

/* ---- calls into JavaScript ---- */
static Obj *fresh; /* the string JavaScript just made, which already carries its own reference */
EMSCRIPTEN_KEEPALIVE void *kalagas_js_string(const char *s) { return fresh = string_from(s); }
EMSCRIPTEN_KEEPALIVE const char *kalagas_js_text(Obj *o) { return o && o->kind == K_STRING ? o->data : NULL; }
EMSCRIPTEN_KEEPALIVE void kalagas_js_raise(const char *msg) { raise_error(msg); }

EM_JS(void, kalagas_java_call, (const char *cls, const char *name, const char *sig, void *self, void *args, void *result), {
    var key = UTF8ToString(cls) + "." + UTF8ToString(name);
    var signature = UTF8ToString(sig);
    var java = Module["java"] || {};
    var fn = java[key + signature] || java[key];
    if (!fn) {
        var seen = Module["javaMissing"] || (Module["javaMissing"] = {});
        if (!seen[key + signature]) {
            seen[key + signature] = 1;
            err("Kalagas: no web version of Java method " + key + signature);
        }
        return;
    }
    var types = signature.slice(1, signature.indexOf(")")).match(/[[]*(?:L[^;]+;|[A-Z])/g) || [];
    var list = types.map(function (t, i) {
        var at = args + i * 8;
        switch (t[0]) {
            case "Z": return HEAP32[at >> 2] !== 0;
            case "J": return HEAP32[(at + 4) >> 2] * 4294967296 + HEAPU32[at >> 2];
            case "F": return HEAPF32[at >> 2];
            case "D": return HEAPF64[at >> 3];
            case "L": case "[": {
                var p = HEAP32[at >> 2];
                var text = t === "Ljava/lang/String;" || t === "Ljava/lang/CharSequence;" ? _kalagas_js_text(p) : 0;
                return text ? UTF8ToString(text) : p;
            }
            default: return HEAP32[at >> 2];
        }
    });
    function withText(value, use) {
        var text = String(value);
        var size = lengthBytesUTF8(text) + 1;
        var p = _malloc(size);
        stringToUTF8(text, p, size);
        var r = use(p);
        _free(p);
        return r;
    }
    var value;
    try {
        value = fn.apply(null, [self].concat(list));
    } catch (e) {
        withText(key + ": " + (e && e.message || e), function (p) { _kalagas_js_raise(p); });
        return;
    }
    switch (signature[signature.indexOf(")") + 1]) {
        case "V": break;
        case "J": {
            var big = Math.trunc(Number(value) || 0);
            HEAP32[result >> 2] = big >>> 0;
            HEAP32[(result + 4) >> 2] = Math.floor(big / 4294967296);
            break;
        }
        case "F": HEAPF32[result >> 2] = value; break;
        case "D": HEAPF64[result >> 3] = value; break;
        case "L": case "[":
            HEAP32[result >> 2] = value == null ? 0 : typeof value === "number" ? value
                : withText(value, function (p) { return _kalagas_js_string(p); });
            break;
        default: HEAP32[result >> 2] = value;
    }
});

static const char *next_type(const char *p) { /* past one type in a signature */
    while (*p == '[') p++;
    if (*p == 'L') while (*p && *p != ';') p++;
    return *p ? p + 1 : p;
}
const char *kalagas_jni_signature(jmethodID id) { return id ? ((const Member *)id)->sig : NULL; }
int kalagas_jni_arg_count(const char *sig) {
    int n = 0;
    for (const char *p = sig + 1; *p && *p != ')'; p = next_type(p)) n++;
    return n;
}
static jvalue call(jobject self, jmethodID id, const jvalue *in) {
    const Member *m = (const Member *)id;
    jvalue args[64], r;
    memset(args, 0, sizeof args);
    memset(&r, 0, sizeof r);
    if (!m) { raise_error("call through a null method id"); return r; }
    int n = 0;
    for (const char *p = m->sig + 1; *p && *p != ')' && n < 64; p = next_type(p), n++) {
        switch (*p) { /* widen small integers, so JavaScript can read 32 bits */
            case 'Z': args[n].i = in[n].z; break;
            case 'B': args[n].i = in[n].b; break;
            case 'C': args[n].i = in[n].c; break;
            case 'S': args[n].i = in[n].s; break;
            default: args[n] = in[n];
        }
    }
    fresh = NULL;
    kalagas_java_call(m->cls->data, m->name, m->sig, self, args, &r);
    const char *ret = strchr(m->sig, ')');
    if (ret && (ret[1] == 'L' || ret[1] == '[') && r.l) {
        if ((Obj *)r.l != fresh) ref(r.l); /* an object JavaScript was given earlier */
        r.l = local((Obj *)r.l);
    }
    return r;
}
static jvalue call_v(jobject self, jmethodID id, va_list ap) {
    const Member *m = (const Member *)id;
    jvalue args[64];
    memset(args, 0, sizeof args);
    int n = 0;
    for (const char *p = m ? m->sig + 1 : ""; *p && *p != ')' && n < 64; p = next_type(p), n++) {
        switch (*p) {
            case 'Z': args[n].z = va_arg(ap, int) != 0; break;
            case 'B': args[n].b = va_arg(ap, int); break;
            case 'C': args[n].c = va_arg(ap, int); break;
            case 'S': args[n].s = va_arg(ap, int); break;
            case 'I': args[n].i = va_arg(ap, jint); break;
            case 'J': args[n].j = va_arg(ap, jlong); break;
            case 'F': args[n].f = (jfloat)va_arg(ap, double); break;
            case 'D': args[n].d = va_arg(ap, double); break;
            default: args[n].l = va_arg(ap, jobject);
        }
    }
    return call(self, id, args);
}

/* ---- function table ---- */
static jint GetVersion(JNIEnv *env) { return JNI_VERSION_1_6; }
static jclass FindClass(JNIEnv *env, const char *name) { return (jclass)class_named(name); }
static jthrowable ExceptionOccurred(JNIEnv *env) {
    if (!pending) return NULL;
    Obj *o = make(K_OBJECT);
    o->cls = class_named("java/lang/RuntimeException");
    return (jthrowable)local(o);
}
static jboolean ExceptionCheck(JNIEnv *env) { return pending != NULL; }
static void ExceptionDescribe(JNIEnv *env) { if (pending) fprintf(stderr, "Java exception: %s\n", pending); }
static void ExceptionClear(JNIEnv *env) { free(pending); pending = NULL; }
static void FatalError(JNIEnv *env, const char *msg) { fprintf(stderr, "JNI FatalError: %s\n", msg); abort(); }
static jint ThrowNew(JNIEnv *env, jclass cls, const char *msg) { raise_error(msg ? msg : ""); return 0; }
static jobject NewGlobalRef(JNIEnv *env, jobject o) { return (jobject)ref(o); }
static jobject NewLocalRef(JNIEnv *env, jobject o) { return local(ref(o)); }
static jweak NewWeakGlobalRef(JNIEnv *env, jobject o) { return (jweak)ref(o); }
static void DeleteGlobalRef(JNIEnv *env, jobject o) { unref((Obj *)o); }
static void DeleteWeakGlobalRef(JNIEnv *env, jweak o) { unref((Obj *)o); }
static void DeleteLocalRef(JNIEnv *env, jobject o) {
    for (int i = n_locals; o && i-- > 0;)
        if (locals[i] == (Obj *)o) {
            memmove(locals + i, locals + i + 1, (n_locals - i - 1) * sizeof *locals);
            n_locals--;
            for (int f = 0; f < n_frames; f++) if (frames[f] > i) frames[f]--;
            unref((Obj *)o);
            return;
        }
}
static jboolean IsSameObject(JNIEnv *env, jobject a, jobject b) { return a == b; }
static jint PushLocalFrame(JNIEnv *env, jint n) {
    if (n_frames == 64) return JNI_ERR;
    frames[n_frames++] = n_locals;
    return JNI_OK;
}
static jobject PopLocalFrame(JNIEnv *env, jobject keep) {
    if (!n_frames) return keep;
    Obj *k = ref(keep);
    drop_locals(frames[--n_frames]);
    return local(k);
}
static jint EnsureLocalCapacity(JNIEnv *env, jint n) { return JNI_OK; }
static jclass GetObjectClass(JNIEnv *env, jobject o) {
    Obj *x = (Obj *)o;
    if (!x) return NULL;
    switch (x->kind) {
        case K_STRING: return (jclass)class_named("java/lang/String");
        case K_CLASS: return (jclass)class_named("java/lang/Class");
        case K_BUFFER: return (jclass)class_named("java/nio/ByteBuffer");
        case K_ARRAY: { char n[] = { '[', x->type, 0 }; return (jclass)class_named(x->type == 'L' ? "[Ljava/lang/Object;" : n); }
        default: return (jclass)x->cls;
    }
}
/* No class hierarchy here: exact class or java/lang/Object. */
static jboolean IsInstanceOf(JNIEnv *env, jobject o, jclass cls) {
    return !o || GetObjectClass(env, o) == cls || !strcmp(((Obj *)cls)->data, "java/lang/Object");
}
static jobject AllocObject(JNIEnv *env, jclass cls) { Obj *o = make(K_OBJECT); o->cls = (Obj *)cls; return local(o); }
static jmethodID GetMethodID(JNIEnv *env, jclass c, const char *n, const char *s) { return (jmethodID)member(c, n, s, 0); }
static jmethodID GetStaticMethodID(JNIEnv *env, jclass c, const char *n, const char *s) { return (jmethodID)member(c, n, s, 1); }
static jfieldID GetFieldID(JNIEnv *env, jclass c, const char *n, const char *s) { return (jfieldID)member(c, n, s, 0); }
static jfieldID GetStaticFieldID(JNIEnv *env, jclass c, const char *n, const char *s) { return (jfieldID)member(c, n, s, 1); }
static jstring NewStringUTF(JNIEnv *env, const char *s) { return s ? (jstring)local(string_from(s)) : NULL; }
static jstring NewString(JNIEnv *env, const jchar *s, jsize n) {
    char *t = utf8(s, n);
    Obj *o = string_from(t);
    free(t);
    return (jstring)local(o);
}
static jsize GetStringLength(JNIEnv *env, jstring s) { return utf16(((Obj *)s)->data, NULL); }
static jsize GetStringUTFLength(JNIEnv *env, jstring s) { return (jsize)((Obj *)s)->n; }
/* Chars point into the string, so hold a reference until Release. */
static const char *GetStringUTFChars(JNIEnv *env, jstring s, jboolean *c) {
    if (c) *c = JNI_FALSE;
    return s ? ref(s)->data : NULL;
}
static void ReleaseStringUTFChars(JNIEnv *env, jstring s, const char *p) { unref((Obj *)s); }
static const jchar *GetStringChars(JNIEnv *env, jstring s, jboolean *c) {
    Obj *o = ref(s);
    if (c) *c = JNI_FALSE;
    if (!o->wide) {
        o->wide = xalloc((utf16(o->data, NULL) + 1) * sizeof(jchar));
        utf16(o->data, o->wide);
    }
    return o->wide;
}
static void ReleaseStringChars(JNIEnv *env, jstring s, const jchar *p) { unref((Obj *)s); }
static void GetStringUTFRegion(JNIEnv *env, jstring s, jsize at, jsize n, char *out) {
    const jchar *w = GetStringChars(env, s, NULL);
    if (at < 0 || n < 0 || at + n > GetStringLength(env, s)) raise_error("StringIndexOutOfBoundsException");
    else { char *t = utf8(w + at, n); strcpy(out, t); free(t); }
    ReleaseStringChars(env, s, w);
}
static Obj *array(char type, jsize n) {
    Obj *o = make(K_ARRAY);
    o->type = type;
    o->n = n;
    o->data = xalloc((size_t)n * item_size(type));
    return o;
}
static int inside(jarray a, jsize at, jsize n) {
    if (at >= 0 && n >= 0 && (jlong)at + n <= ((Obj *)a)->n) return 1;
    raise_error("ArrayIndexOutOfBoundsException");
    return 0;
}
static jsize GetArrayLength(JNIEnv *env, jarray a) { return (jsize)((Obj *)a)->n; }
static jobjectArray NewObjectArray(JNIEnv *env, jsize n, jclass cls, jobject init) {
    Obj *o = array('L', n);
    for (jsize i = 0; init && i < n; i++) ((Obj **)o->data)[i] = ref(init);
    return (jobjectArray)local(o);
}
static jobject GetObjectArrayElement(JNIEnv *env, jobjectArray a, jsize i) {
    return inside((jarray)a, i, 1) ? local(ref((jobject)((Obj **)((Obj *)a)->data)[i])) : NULL;
}
static void SetObjectArrayElement(JNIEnv *env, jobjectArray a, jsize i, jobject v) {
    if (!inside((jarray)a, i, 1)) return;
    Obj **slot = (Obj **)((Obj *)a)->data + i, *old = *slot;
    *slot = ref(v);
    unref(old);
}
static void *GetPrimitiveArrayCritical(JNIEnv *env, jarray a, jboolean *c) { if (c) *c = JNI_FALSE; return ref(a)->data; }
static void ReleasePrimitiveArrayCritical(JNIEnv *env, jarray a, void *p, jint mode) { if (mode != JNI_COMMIT) unref((Obj *)a); }
static jint RegisterNatives(JNIEnv *env, jclass cls, const JNINativeMethod *m, jint n) {
    for (jint i = 0; i < n; i++) {
        Native *x = xalloc(sizeof *x);
        *x = (Native){ (Obj *)cls, copy(m[i].name), copy(m[i].signature), m[i].fnPtr, natives };
        natives = x;
    }
    return JNI_OK;
}
static jint UnregisterNatives(JNIEnv *env, jclass cls) {
    for (Native *x = natives; x; x = x->next) if (x->cls == (Obj *)cls) x->fn = NULL;
    return JNI_OK;
}
void *kalagas_jni_native(const char *cls, const char *name, const char *sig) {
    for (Native *x = natives; x; x = x->next)
        if (x->fn && !strcmp(x->cls->data, cls) && !strcmp(x->name, name) && (!sig || !strcmp(x->sig, sig))) return x->fn;
    return NULL;
}
static jint MonitorEnter(JNIEnv *env, jobject o) { return JNI_OK; }
static jint MonitorExit(JNIEnv *env, jobject o) { return JNI_OK; }
static jint GetJavaVM(JNIEnv *env, JavaVM **vm) { *vm = kalagas_jni_vm(); return JNI_OK; }
static jobject NewDirectByteBuffer(JNIEnv *env, void *p, jlong n) { Obj *o = make(K_BUFFER); o->data = p; o->n = n; return local(o); }
static void *GetDirectBufferAddress(JNIEnv *env, jobject b) { return b && ((Obj *)b)->kind == K_BUFFER ? ((Obj *)b)->data : NULL; }
static jlong GetDirectBufferCapacity(JNIEnv *env, jobject b) { return b && ((Obj *)b)->kind == K_BUFFER ? ((Obj *)b)->n : -1; }

static jobject NewObjectA(JNIEnv *env, jclass cls, jmethodID id, const jvalue *a) {
    jobject o = AllocObject(env, cls);
    call(o, id, a);
    return o;
}
static jobject NewObjectV(JNIEnv *env, jclass cls, jmethodID id, va_list ap) {
    jobject o = AllocObject(env, cls);
    call_v(o, id, ap);
    return o;
}
static jobject NewObject(JNIEnv *env, jclass cls, jmethodID id, ...) {
    va_list ap; va_start(ap, id);
    jobject o = NewObjectV(env, cls, id, ap);
    va_end(ap);
    return o;
}
#define VOIDS(N, SELF) \
    static void N##A(JNIEnv *env, SELF o, jmethodID m, const jvalue *a) { call((jobject)o, m, a); } \
    static void N##V(JNIEnv *env, SELF o, jmethodID m, va_list ap) { call_v((jobject)o, m, ap); } \
    static void N(JNIEnv *env, SELF o, jmethodID m, ...) { va_list ap; va_start(ap, m); call_v((jobject)o, m, ap); va_end(ap); }
VOIDS(CallVoidMethod, jobject)
VOIDS(CallStaticVoidMethod, jclass)

static jvalue *slot(Obj *o, const Member *id, int create) {
    for (Field *f = o ? o->fields : NULL; f; f = f->next) if (f->id == id) return &f->v;
    if (!create || !o) return NULL;
    Field *f = xalloc(sizeof *f);
    f->id = id;
    f->next = o->fields;
    o->fields = f;
    return &f->v;
}
static void hold(jvalue *v, char type) { if (type == 'L') ref(v->l); }
static jvalue get_field(jobject o, jfieldID id) {
    jvalue zero, *v = slot((Obj *)o, (const Member *)id, 0);
    memset(&zero, 0, sizeof zero);
    return v ? *v : zero;
}
static void set_field(jobject o, jfieldID id, jvalue v, char type) {
    jvalue *s = slot((Obj *)o, (const Member *)id, 1);
    if (!s) { raise_error("field set on a null object"); return; }
    hold(&v, type);
    if (type == 'L') unref((Obj *)s->l);
    *s = v;
}
#define READ(S, V, L) (S == 'L' ? (hold(&V, 'L'), V.l = local((Obj *)V.l), V.L) : V.L)
#define CALLS(N, T, L, SELF) \
    static T N##A(JNIEnv *env, SELF o, jmethodID m, const jvalue *a) { return call((jobject)o, m, a).L; } \
    static T N##V(JNIEnv *env, SELF o, jmethodID m, va_list ap) { return call_v((jobject)o, m, ap).L; } \
    static T N(JNIEnv *env, SELF o, jmethodID m, ...) { va_list ap; va_start(ap, m); T r = call_v((jobject)o, m, ap).L; va_end(ap); return r; }
#define X(N, T, L, S) \
    CALLS(Call##N##Method, T, L, jobject) \
    CALLS(CallStatic##N##Method, T, L, jclass) \
    static T Get##N##Field(JNIEnv *env, jobject o, jfieldID f) { jvalue v = get_field(o, f); return READ(S, v, L); } \
    static void Set##N##Field(JNIEnv *env, jobject o, jfieldID f, T x) { jvalue v; memset(&v, 0, sizeof v); v.L = x; set_field(o, f, v, S); } \
    static T GetStatic##N##Field(JNIEnv *env, jclass o, jfieldID f) { jvalue v = get_field((jobject)o, f); return READ(S, v, L); } \
    static void SetStatic##N##Field(JNIEnv *env, jclass o, jfieldID f, T x) { jvalue v; memset(&v, 0, sizeof v); v.L = x; set_field((jobject)o, f, v, S); }
KJNI_VALUES(X)
#undef X
#define X(N, T, L, S) \
    static T##Array New##N##Array(JNIEnv *env, jsize n) { return (T##Array)local(array(S, n)); } \
    static T *Get##N##ArrayElements(JNIEnv *env, T##Array a, jboolean *c) { if (c) *c = JNI_FALSE; return ref((jobject)a)->data; } \
    static void Release##N##ArrayElements(JNIEnv *env, T##Array a, T *p, jint mode) { if (mode != JNI_COMMIT) unref((Obj *)a); } \
    static void Get##N##ArrayRegion(JNIEnv *env, T##Array a, jsize i, jsize n, T *out) { if (inside((jarray)a, i, n)) memcpy(out, (T *)((Obj *)a)->data + i, n * sizeof(T)); } \
    static void Set##N##ArrayRegion(JNIEnv *env, T##Array a, jsize i, jsize n, const T *in) { if (inside((jarray)a, i, n)) memcpy((T *)((Obj *)a)->data + i, in, n * sizeof(T)); }
KJNI_PRIMITIVES(X)
#undef X

static const struct JNINativeInterface table = {
#define X(R, N, P) .N = N,
    KJNI_PLAIN(X)
#undef X
#define X(N, P) .N = N,
    KJNI_PLAIN_VOID(X)
#undef X
#define THREE(N) .N = N, .N##V = N##V, .N##A = N##A,
    THREE(NewObject) THREE(CallVoidMethod) THREE(CallStaticVoidMethod)
#define X(N, T, L, S) THREE(Call##N##Method) THREE(CallStatic##N##Method) \
    .Get##N##Field = Get##N##Field, .Set##N##Field = Set##N##Field, \
    .GetStatic##N##Field = GetStatic##N##Field, .SetStatic##N##Field = SetStatic##N##Field,
    KJNI_VALUES(X)
#undef X
#define X(N, T, L, S) .New##N##Array = New##N##Array, .Get##N##ArrayElements = Get##N##ArrayElements, \
    .Release##N##ArrayElements = Release##N##ArrayElements, .Get##N##ArrayRegion = Get##N##ArrayRegion, \
    .Set##N##ArrayRegion = Set##N##ArrayRegion,
    KJNI_PRIMITIVES(X)
#undef X
};

static jint vm_ok(JavaVM *vm) { return JNI_OK; }
static jint vm_attach(JavaVM *vm, JNIEnv **env, void *args) { *env = kalagas_jni_env(); return JNI_OK; }
static jint vm_env(JavaVM *vm, void **env, jint version) { *env = kalagas_jni_env(); return JNI_OK; }
static const struct JNIInvokeInterface vm_table = {
    .DestroyJavaVM = vm_ok, .AttachCurrentThread = vm_attach, .DetachCurrentThread = vm_ok,
    .GetEnv = vm_env, .AttachCurrentThreadAsDaemon = vm_attach,
};

/* Small Android NDK pieces that Emscripten does not have: logging, APK assets, system properties. */
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/system_properties.h>

int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
    FILE *f = prio >= ANDROID_LOG_WARN ? stderr : stdout;
    fprintf(f, "%s: ", tag ? tag : "");
    int n = vfprintf(f, fmt, ap);
    fputc('\n', f);
    return n;
}
int __android_log_print(int prio, const char *tag, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = __android_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return n;
}
int __android_log_write(int prio, const char *tag, const char *text) {
    return __android_log_print(prio, tag, "%s", text);
}
void __android_log_assert(const char *cond, const char *tag, const char *fmt, ...) {
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        __android_log_vprint(ANDROID_LOG_FATAL, tag, fmt, ap);
        va_end(ap);
    } else {
        __android_log_print(ANDROID_LOG_FATAL, tag, "assertion failed: %s", cond ? cond : "");
    }
    abort();
}

struct AAsset { FILE *f; off_t size; void *buffer; };
struct AAssetDir { DIR *d; char path[512]; };

static int asset_path(char *out, size_t cap, const char *name) {
    return snprintf(out, cap, "/assets/%s", name ? name : "") < (int)cap;
}
AAssetManager *AAssetManager_fromJava(JNIEnv *env, jobject manager) {
    static int only;
    (void)env; (void)manager;
    return (AAssetManager *)&only;
}
AAsset *AAssetManager_open(AAssetManager *mgr, const char *name, int mode) {
    char path[512];
    struct stat st;
    (void)mgr; (void)mode;
    if (!asset_path(path, sizeof path, name) || stat(path, &st) || !S_ISREG(st.st_mode)) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    AAsset *a = calloc(1, sizeof *a);
    a->f = f;
    a->size = st.st_size;
    return a;
}
int AAsset_read(AAsset *a, void *buf, size_t count) {
    size_t n = fread(buf, 1, count, a->f);
    return n == 0 && ferror(a->f) ? -1 : (int)n;
}
off_t AAsset_seek(AAsset *a, off_t offset, int whence) { return fseeko(a->f, offset, whence) ? -1 : ftello(a->f); }
int64_t AAsset_seek64(AAsset *a, int64_t offset, int whence) { return AAsset_seek(a, (off_t)offset, whence); }
off_t AAsset_getLength(AAsset *a) { return a->size; }
int64_t AAsset_getLength64(AAsset *a) { return a->size; }
off_t AAsset_getRemainingLength(AAsset *a) { return a->size - ftello(a->f); }
const void *AAsset_getBuffer(AAsset *a) {
    if (!a->buffer) {
        off_t at = ftello(a->f);
        a->buffer = malloc(a->size + 1);
        if (!a->buffer) return NULL;
        rewind(a->f);
        size_t n = fread(a->buffer, 1, a->size, a->f);
        ((char *)a->buffer)[n] = 0;
        fseeko(a->f, at, SEEK_SET);
    }
    return a->buffer;
}
/* Callers treat a negative result as "compressed asset" and fall back to AAsset_read. */
int AAsset_openFileDescriptor(AAsset *a, off_t *start, off_t *length) { (void)a; (void)start; (void)length; return -1; }
int AAsset_isAllocated(AAsset *a) { return a->buffer != NULL; }
void AAsset_close(AAsset *a) {
    if (!a) return;
    fclose(a->f);
    free(a->buffer);
    free(a);
}
AAssetDir *AAssetManager_openDir(AAssetManager *mgr, const char *name) {
    AAssetDir *d = calloc(1, sizeof *d);
    (void)mgr;
    if (asset_path(d->path, sizeof d->path, name)) d->d = opendir(d->path);
    return d; /* Android returns an empty listing, not NULL, for a missing folder */
}
const char *AAssetDir_getNextFileName(AAssetDir *d) {
    struct dirent *e;
    while (d->d && (e = readdir(d->d))) {
        char full[800];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", d->path, e->d_name);
        if (!stat(full, &st) && S_ISREG(st.st_mode)) return e->d_name;
    }
    return NULL;
}
void AAssetDir_rewind(AAssetDir *d) { if (d->d) rewinddir(d->d); }
void AAssetDir_close(AAssetDir *d) { if (d->d) closedir(d->d); free(d); }

int __system_property_get(const char *name, char *value) {
    const char *v = !strcmp(name, "ro.build.version.sdk") ? "30" : !strcmp(name, "ro.product.model") ? "Web" : "";
    strcpy(value, v);
    return (int)strlen(v);
}

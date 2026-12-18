#pragma once
/* APK assets, read from the files that Emscripten packs under /assets. */
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AAssetManager AAssetManager;
typedef struct AAssetDir AAssetDir;
typedef struct AAsset AAsset;
enum { AASSET_MODE_UNKNOWN, AASSET_MODE_RANDOM, AASSET_MODE_STREAMING, AASSET_MODE_BUFFER };
AAsset *AAssetManager_open(AAssetManager *mgr, const char *name, int mode);
AAssetDir *AAssetManager_openDir(AAssetManager *mgr, const char *name);
const char *AAssetDir_getNextFileName(AAssetDir *dir);
void AAssetDir_rewind(AAssetDir *dir);
void AAssetDir_close(AAssetDir *dir);
int AAsset_read(AAsset *a, void *buf, size_t count);
off_t AAsset_seek(AAsset *a, off_t offset, int whence);
int64_t AAsset_seek64(AAsset *a, int64_t offset, int whence);
off_t AAsset_getLength(AAsset *a);
int64_t AAsset_getLength64(AAsset *a);
off_t AAsset_getRemainingLength(AAsset *a);
const void *AAsset_getBuffer(AAsset *a);
int AAsset_openFileDescriptor(AAsset *a, off_t *start, off_t *length);
int AAsset_isAllocated(AAsset *a);
void AAsset_close(AAsset *a);
#ifdef __cplusplus
}
#endif

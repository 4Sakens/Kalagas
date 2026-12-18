#pragma once
#include "kl_rt.h"
/* Load the images, start the libraries, and run JNI_OnLoad in the listed ones, as System.loadLibrary would. The list ends in 0. */
int kl_jni_start(const char *folder, const char *const *libraries);
/* Call a native method. Arguments from x1 on must already be in kl_cpu. */
int kl_jni_invoke(uint64_t *cache, const char *symbol, const char *long_symbol, const char *cls, const char *name, const char *sig);

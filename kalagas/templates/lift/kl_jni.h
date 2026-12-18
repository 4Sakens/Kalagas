#pragma once
#include "kl_rt.h"
/* Load the image, start the library, and run its JNI_OnLoad. */
int kl_jni_start(const char *image);
/* Call a native method. Arguments from x1 on must already be in kl_cpu. */
int kl_jni_invoke(uint64_t *cache, const char *symbol, const char *long_symbol, const char *cls, const char *name, const char *sig);

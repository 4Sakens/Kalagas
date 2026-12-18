/* Headers for the generated import bridges in tables.c. */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "kl_rt.h"
#include <ctype.h>
#include <locale.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#ifdef KALAGAS_WEB
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <android/log.h>
#endif
/* Bionic's checked functions are the plain ones with an extra size. */
#define __memcpy_chk(a, b, n, m) memcpy(a, b, n)
#define __memmove_chk(a, b, n, m) memmove(a, b, n)
#define __memset_chk(a, b, n, m) memset(a, b, n)
#define __strcpy_chk(a, b, m) strcpy(a, b)
#define __strcat_chk(a, b, m) strcat(a, b)
#define __strncpy_chk(a, b, n, m) strncpy(a, b, n)
#define __strncpy_chk2(a, b, n, m, k) strncpy(a, b, n)
#define __strncat_chk(a, b, n, m) strncat(a, b, n)
#define __strlen_chk(a, m) strlen(a)
#define __strchr_chk(a, b, m) strchr(a, b)
#define __strrchr_chk(a, b, m) strrchr(a, b)
#define _Znwm(n) malloc((n) ? (n) : 1)
#define _Znam(n) malloc((n) ? (n) : 1)
#define _ZdlPv(p) free(p)
#define _ZdaPv(p) free(p)
#define _ZdlPvm(p, n) free(p)
#define _ZdaPvm(p, n) free(p)

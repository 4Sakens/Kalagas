"""Write rust/src/bridges.txt: how each Android import is passed on. Needs the GLES and EGL headers from Emscripten.

Letters: i u 32-bit, l 64-bit, z size_t, p pointer, F FILE*, f float, d double, v nothing. "!" is written by hand in kl_libc.c, kl_threads.c or kl_posix.c, "=" is a variable.
A 3 at the end marks OpenGL ES 3.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLAIN = """
d:d sin cos tan asin acos atan sinh cosh tanh asinh acosh atanh exp exp2 expm1 log log2 log10 log1p sqrt cbrt floor ceil round trunc rint nearbyint fabs erf tgamma lgamma
f:f sinf cosf tanf asinf acosf atanf sinhf coshf tanhf expf exp2f expm1f logf log2f log10f log1pf sqrtf cbrtf floorf ceilf roundf truncf rintf nearbyintf fabsf
d:dd pow atan2 fmod hypot fmin fmax fdim copysign remainder
f:ff powf atan2f fmodf hypotf fminf fmaxf fdimf copysignf remainderf
d:di ldexp scalbn
f:fi ldexpf scalbnf
d:dp frexp modf
f:fp frexpf modff
l:d lround llround lrint
l:f lroundf llroundf lrintf
d:ddd fma
f:fff fmaf
i:i abs isalpha isdigit isalnum isspace isupper islower ispunct isprint isxdigit iscntrl isgraph tolower toupper putchar
l:l labs llabs
p:ppz memcpy memmove strncpy strncat __strcpy_chk __strcat_chk
p:piz memset memchr __strchr_chk __strrchr_chk
i:ppz memcmp strncmp strncasecmp bcmp wcsncmp wmemcmp
p:ppz wmemcpy wmemmove
p:piz wmemchr wmemset
z:p wcslen
i:pp wcscmp
p:pp wcscpy wcscat wcsstr
p:ppz wcsncpy
p:pi wcschr wcsrchr
i:i iswalpha iswdigit iswalnum iswspace iswupper iswlower iswpunct iswprint iswxdigit iswcntrl towupper towlower
p:ppp freopen
p:ip fdopen
i:pp strcmp strcasecmp strcoll rename
z:p strlen
z:pz strnlen __strlen_chk
p:pp strcpy strcat strstr strpbrk strtok stpcpy fopen
z:pp strspn strcspn
p:pi strchr strrchr
p:p strdup getenv
p:i strerror
p:ppzz __memcpy_chk __memmove_chk __strncpy_chk __strncat_chk
p:ppzzz __strncpy_chk2
p:pizz __memset_chk
p:z malloc _Znwm _Znam
p:zz calloc memalign aligned_alloc
p:pz realloc
v:p free _ZdlPv _ZdaPv
v:pz _ZdlPvm _ZdaPvm bzero
i:p atoi puts remove unlink
l:p atol atoll
d:p atof
i:pi access mkdir
i: rand
v:u srand srandom
l: lrand48 random
v:l srand48
d: drand48
v:i exit _exit
i:F fclose fflush fgetc getc feof ferror fileno
v:F rewind clearerr
z:pzzF fread fwrite
i:Fli fseek fseeko
l:F ftell ftello
p:piF fgets
i:pF fputs
i:iF fputc putc ungetc
p:ppi AAssetManager_open
p:pp AAssetManager_openDir
p:p AAssetDir_getNextFileName AAsset_getBuffer
v:p AAssetDir_rewind AAssetDir_close AAsset_close
i:ppz AAsset_read
l:pli AAsset_seek AAsset_seek64
l:p AAsset_getLength AAsset_getLength64 AAsset_getRemainingLength
i:ppp AAsset_openFileDescriptor
i:p AAsset_isAllocated
i:ipp __android_log_write
"""
# Declared in egl.h, but Emscripten has no such functions.
NO_EGL = """eglBindTexImage eglClientWaitSync eglCopyBuffers eglCreatePbufferFromClientBuffer eglCreatePixmapSurface eglDestroyImage
eglDestroySync eglGetSyncAttrib eglReleaseTexImage eglWaitSync""".split()
TYPES = {**dict.fromkeys("GLfloat GLclampf".split(), "f"), **dict.fromkeys("GLenum GLuint GLbitfield GLboolean GLubyte EGLBoolean EGLenum".split(), "u"),
         **dict.fromkeys("GLint GLsizei EGLint".split(), "i"), **dict.fromkeys("GLsizeiptr GLintptr GLuint64".split(), "l"),
         **dict.fromkeys("GLsync EGLDisplay EGLSurface EGLContext EGLConfig EGLNativeDisplayType EGLNativeWindowType EGLNativePixmapType EGLClientBuffer EGLSync EGLImage".split(), "p"),
         "void": "v", "EGLTime": "l", "EGLAttrib": "l"}


def main(include):
    out = {n: sig for sig, *names in (line.split() for line in PLAIN.strip().splitlines()) for n in names}
    src = "\n".join((ROOT / "kalagas/templates/lift" / f).read_text("utf-8") for f in ("kl_libc.c", "kl_threads.c", "kl_posix.c"))
    custom = re.findall(r"^\s*H\((\w+)", src, re.M)
    custom += [n for line in src.splitlines() if re.match(r"(PARSE|OK|SETJMP|LONGJMP|STAT|BROKEN_DOWN|OFFLINE|NUMBER)\(", line)
               for n in re.findall(r"(?:PARSE|OK|SETJMP|LONGJMP|STAT|BROKEN_DOWN|OFFLINE|NUMBER)\((\w+)", line)]
    for n in dict.fromkeys(custom):
        if n != "name":
            assert n not in out, n
            out[n] = "!"
    out.update(dict.fromkeys(("stdin", "stdout", "stderr", "environ", "__sF", "__stack_chk_guard"), "="))
    text = "".join((Path(include) / h).read_text("utf-8") for h in ("GLES3/gl3.h", "EGL/egl.h"))
    es2 = (Path(include) / "GLES2/gl2.h").read_text("utf-8")
    skipped = []
    for ret, name, args in re.findall(r"(?:GL_APICALL|EGLAPI)\s+([\w\s*]+?)\s*(?:GL_APIENTRY|EGLAPIENTRY)\s+(\w+)\s*\(([^)]*)\)", text):
        if name in out:
            continue
        if re.search(r"\*\s*(const)?\s*\*", args) or "Platform" in name or name in NO_EGL:
            skipped.append(name)  # arrays of pointers need handwritten code
            continue
        parts = [] if args.strip() == "void" else args.split(",")
        out[name] = ("p" if "*" in ret else TYPES[ret.split()[-1]]) + ":" + \
            "".join("p" if "*" in a else TYPES[a.replace("const", "").split()[0]] for a in parts)
        if name.startswith("gl") and not re.search(rf"\b{name}\b", es2):
            out[name] += " 3"
    (ROOT / "rust/src/bridges.txt").write_text("".join(f"{n} {s}\n" for n, s in sorted(out.items())), "utf-8")
    print(f"{len(out)} bridges. Left out: {', '.join(skipped)}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "/usr/share/emscripten/system/include")

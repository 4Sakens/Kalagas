#include <stdio.h>
#ifdef LIFTED
#include "kl_rt.h"
#ifdef __EMSCRIPTEN__ /* version 3.1.6 loses a main that takes arguments */
int main(void) {
    int argc = 2;
    const char *argv[] = {"", "/l"};
#else
int main(int argc, char **argv) {
#endif
    static char out[65536];
    if (!kl_load(argc > 1 ? argv[1] : ".")) return 2;
    kl_attach(&kl_cpu);
    kl_cpu.x[0] = (uintptr_t)out;
    kl_invoke(kl_export("run"));
    fputs(out, stdout);
    return 0;
}
#else
void run(char *);
int main(void) { static char out[65536]; run(out); fputs(out, stdout); return 0; }
#endif

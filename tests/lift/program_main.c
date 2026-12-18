#include <stdio.h>
#ifdef LIFTED
#include "kl_rt.h"
int main(int argc, char **argv) {
    static char out[65536];
    if (!kl_load(argc > 1 ? argv[1] : "image.bin")) return 2;
    kl_cpu.x[0] = (uintptr_t)out;
    kl_invoke(kl_export("run"));
    fputs(out, stdout);
    return 0;
}
#else
void run(char *);
int main(void) { static char out[65536]; run(out); fputs(out, stdout); return 0; }
#endif

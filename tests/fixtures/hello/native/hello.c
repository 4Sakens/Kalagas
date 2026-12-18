/* Built without the NDK, only to have a real Android-style ELF to read. See tests/fixtures/README.md */
extern int __android_log_print(int, const char *, const char *, ...);
extern void glClear(unsigned);
extern void glMatrixMode(unsigned);
extern int slCreateEngine(void *, int, void *, int, void *, void *);
extern void vkCreateInstance(void);
extern int pthread_create(void *, void *, void *, void *);
extern void *malloc(unsigned long);
int JNI_OnLoad(void *vm, void *r) { return 0x10006; }
int Java_com_kalagas_hello_MainActivity_add__II(void *e, void *c, int a, int b) { return a + b; }
void Java_com_kalagas_hello_MainActivity_draw_1frame(void *e, void *o, float t, long long n) {
    __android_log_print(4, "hello", "frame");
    glClear(0x4000); glMatrixMode(0x1701); slCreateEngine(malloc(4), 0, 0, 0, 0, 0); vkCreateInstance(); pthread_create(0, 0, 0, 0);
}

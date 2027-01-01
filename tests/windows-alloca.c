// Compile as C and C++. The caller checks nested calls from a separate object.
#ifdef __cplusplus
extern "C" {
#endif
typedef __SIZE_TYPE__ Size;
void *_alloca(Size);
int inspect(unsigned char *, unsigned char *, unsigned char *, Size, int);

int storage(Size n, int level) {
    unsigned char *p = (unsigned char *)_alloca(n);
    if (!p || ((Size)p & 15)) return 1;
    if (!n) return 0;
    p[0] = 17;
    p[n - 1] = 38;
#ifdef __cplusplus
    unsigned char *q = (unsigned char *)::_alloca(n + 1);
#else
    unsigned char *q = (unsigned char *)_alloca(n + 1);
#endif
    if (!q || p == q || ((Size)q & 15)) return 2;
    q[n] = 71;
    unsigned char *r = (unsigned char *)__builtin_alloca_with_align(n, 512);
    if (!r || ((Size)r & 63)) return 3;
    r[0] = 42;
    if (inspect(p, q, r, n, level)) return 4;
    if (p[0] != 3 || p[n - 1] != 38 || q[n] != 71 || r[0] != 42) return 5;
    return 0;
}
#ifdef __cplusplus
}
#endif

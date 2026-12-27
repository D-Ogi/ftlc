// MIT License, see LICENSE
// Compile with clang-cl to obtain the Windows ABI independently of FTLC.
typedef struct { unsigned x, y, z; } Grid;
typedef struct { float x, y; } Pair;
__declspec(dllexport) Grid grid(Grid d, float x, double y, int z, float w) {
    if ((unsigned long long)&d & 15) return (Grid){0};
    d.x += (unsigned)x;
    d.y += (unsigned)y;
    d.z += z + (unsigned)w;
    return d;
}
__declspec(dllexport) Pair pair_sum(Pair p, float x, double y, int z, float w) {
    return (Pair){p.x + x + z, p.y + (float)y + w};
}
int _fltused;

typedef struct { unsigned char x; } Byte;
typedef struct { unsigned short x; } Half;
typedef struct { unsigned x; } Word;
typedef struct { unsigned char v[3]; } Three;
__declspec(dllexport) Byte bump_byte(Byte a) { ++a.x; return a; }
__declspec(dllexport) Half bump_half(Half a) { ++a.x; return a; }
__declspec(dllexport) Word bump_word(Word a) { ++a.x; return a; }
__declspec(dllexport) Three bump_three(Three a) { ++a.v[2]; return a; }

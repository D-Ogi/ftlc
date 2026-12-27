// MIT License, see LICENSE
// Verify the C declarator and copy-in path independently of C++ overload handling.
typedef struct { unsigned x, y, z; } Grid;
typedef struct { float x, y; } Pair;

__attribute__((import_module("ftlc_abi.dll"), import_name("grid")))
Grid grid_c(Grid, float, double, int, float);
[[gnu::import_module("ftlc_abi.dll"), gnu::import_name("pair_sum")]]
Pair pair_c(Pair, float, double, int, float);

[[gnu::import_module("KERNEL32.dll")]] void *GetModuleHandleA(const char *);
[[gnu::import_module("KERNEL32.dll")]] void *GetProcAddress(void *, const char *);
[[gnu::import_module("*")]] Grid dynamic_grid(void *, Grid, float, double, int, float);

typedef struct { unsigned char x; } Byte;
typedef struct { unsigned short x; } Half;
typedef struct { unsigned x; } Word;
typedef struct { unsigned char v[3]; } Three;
[[gnu::import_module("ftlc_abi.dll")]] Byte bump_byte(Byte);
[[gnu::import_module("ftlc_abi.dll")]] Half bump_half(Half);
[[gnu::import_module("ftlc_abi.dll")]] Word bump_word(Word);
[[gnu::import_module("ftlc_abi.dll")]] Three bump_three(Three);

int main(void) {
    if (bump_byte((Byte){201}).x != 202 || bump_half((Half){50101}).x != 50102
        || bump_word((Word){0xaabbccdd}).x != 0xaabbccde) return 4;
    Three a = {{1, 2, 3}};
    Three b = bump_three(a);
    if (a.v[2] != 3 || b.v[0] != 1 || b.v[1] != 2 || b.v[2] != 4) return 5;
    Grid original = {3, 5, 7};
    Grid changed = grid_c(original, 1, 2, 3, 4);
    Pair pair = pair_c((Pair){2, 3}, 1, 2, 3, 4);
    void *grid = GetProcAddress(GetModuleHandleA("ftlc_abi.dll"), "grid");
    if (!grid) return 2;
    Grid other = dynamic_grid(grid, original, 4, 5, 6, 7);
    if (other.x != 7 || other.y != 10 || other.z != 20) return 3;
    return original.x != 3 || changed.x != 4 || changed.y != 7 || changed.z != 14
        || pair.x != 6 || pair.y != 9;
}

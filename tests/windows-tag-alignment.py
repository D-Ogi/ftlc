"""Check Win64 __declspec(align) before a tagged type in C and C++."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#ifdef __cplusplus
#define ALIGN(T) alignof(T)
#define CHECK(x) static_assert(x, #x)
#else
#define ALIGN(T) _Alignof(T)
#define CHECK(x) _Static_assert(x, #x)
#endif
#define FIELD __declspec(align(32))
#define OFFSET(T, m) __builtin_offsetof(T, m)
struct Target { int n; };
union Choice { int i; char c[4]; };
struct Slot { FIELD struct Target *value; void *rest[3]; };
struct Batch { void *p; struct Slot data[2]; char tail; };
struct ByValue { char c; FIELD struct Target target; char end; };
struct ByUnion { char c; FIELD union Choice *p; char end; };
struct Array { char c; FIELD struct Target arr[2]; char end; };
struct Qualified { char c; FIELD struct Target const *p; };
struct Volatile { char c; FIELD union Choice volatile *p; };
struct Other { struct Target t; union Choice u; };
struct __declspec(align(16)) Explicit { char x; };
CHECK(ALIGN(struct Slot) == 32);
CHECK(sizeof(struct Slot) == 32);
CHECK(OFFSET(struct Batch, data) == 32);
CHECK(OFFSET(struct Batch, tail) == 96);
CHECK(sizeof(struct Batch) == 128);
CHECK(OFFSET(struct ByValue, target) == 32);
CHECK(OFFSET(struct ByValue, end) == 36);
CHECK(OFFSET(struct ByUnion, p) == 32);
CHECK(OFFSET(struct ByUnion, end) == 40);
CHECK(OFFSET(struct Array, arr) == 32);
CHECK(OFFSET(struct Array, end) == 40);
CHECK(ALIGN(struct Target) == 4 && ALIGN(union Choice) == 4);
CHECK(ALIGN(struct Other) == 4 && sizeof(struct Other) == 8);
CHECK(OFFSET(struct Qualified, p) == 32);
CHECK(OFFSET(struct Volatile, p) == 32);
CHECK(ALIGN(struct Explicit) == 16);
#ifdef __cplusplus
class Box { int i; };
FIELD struct Derived final : Box { char c; };
CHECK(ALIGN(Derived) == 32 && sizeof(Derived) == 32);
struct ClassRef { char c; FIELD class Box *ptr; };
CHECK(OFFSET(ClassRef, ptr) == 32);
#endif
"""
with tempfile.TemporaryDirectory() as tmp:
    for ext in ("c", "cpp"):
        path = Path(tmp, "test." + ext)
        path.write_text(source)
        std = "c11" if ext == "c" else "c++17"
        sp.run(["clang-cl", "/nologo", "/clang:-std=" + std, "/c", path, "/Foref.obj"],
               cwd=tmp, check=True, timeout=30)
        for opt in ("-O0", "-O3"):
            sp.run([compiler, "--cache=off", "-std=" + std, opt, "-c", path, "-o", "test.obj"],
                   cwd=tmp, check=True, timeout=30)
            print(std, opt, "Win64 tagged field alignment OK")

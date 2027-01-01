"""Exercise the private exception ABI. Keep each C++ source in its own object."""
from pathlib import Path
import ctypes
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
common = [compiler, "-c", "--cache=off", "--coff-exceptions", "-std=c++20"]
header = """
#include <exception>
template<class T> struct Box { T value; };
struct alignas(64) Aligned { int value; };
struct Left { int first; };
struct Base { int value; };
struct Interface { virtual int run() = 0; };
using Fn = int (*)(int);
Fn select_fn();
Interface* instance();
int produce(int);
int bridge(int);
void partial();
extern int drops;
"""
producer = """
#include <new>
#include <cstdlib>
void* operator new(size_t size) {
    for (;;) {
        if (void* p = std::malloc(size ? size : 1)) return p;
        auto handler = std::get_new_handler();
        if (!handler) throw std::bad_alloc();
        handler();
    }
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
namespace { struct Local {}; }
struct Derived : Left, Base {
    Derived() { first = 8; value = 42; }
    ~Derived() { ++drops; }
};
std::exception_ptr saved() { return std::make_exception_ptr(Aligned{73}); }
int drops = 0;
int produce(int n) {
    if (n == 1) throw 31;
    if (n == 2) throw 2.5;
    if (n == 3) throw std::bad_alloc();
    if (n == 4) throw Derived();
    if (n == 5) throw Local();
    if (n == 6) throw nullptr;
    if (n == 7) { static Derived d; throw &d; }
    if (n == 8) throw Box<Local>{};
    if (n == 9) throw Box<int>{81};
    if (n == 10) throw Aligned{73};
    return 17;
}
Fn select_fn() { return &produce; }
struct Test : Interface { int run() override { return produce(1); } };
Test object;
Interface* instance() { return &object; }
"""
# This unit has no exception keywords. The first field still needs cleanup.
middle = """
struct A { A() {} ~A() { ++drops; } };
struct B { B() { produce(1); } };
struct Pair { A first; B second; Pair() {} };
void partial() { Pair value; }
int bridge(int n) { A guard; return produce(n); }
"""
consumer = """
#include <new>
namespace { struct Local {}; }
int observe(int n) {
    try { return bridge(n); }
    catch (double v) { return v == 2.5 ? 2 : -1; }
    catch (int v) { return v == 31 ? 1 : -2; }
    catch (const std::bad_alloc&) { return 3; }
    catch (const Base& b) { return b.value == 42 ? 4 : -4; }
    catch (Local) { return -5; }
    catch (const Aligned& a) {
        return a.value == 73 && (reinterpret_cast<unsigned long long>(&a) % 64) == 0 ? 10 : -10;
    }
    catch (Box<Local>) { return -8; }
    catch (Box<int> b) { return b.value == 81 ? 9 : -9; }
    catch (const Base* p) { return p ? (p->value == 42 ? 7 : -7) : 6; }
    catch (...) { return n == 8 ? 8 : 5; }
}
std::exception_ptr saved();
int attempts;
void allocation_failure() {
    ++attempts;
    std::set_new_handler(nullptr);
    throw std::bad_alloc();
}
int main() {
    // Exercise the size check without putting the system under memory pressure.
    volatile size_t impossible = static_cast<size_t>(-1);
    if (std::set_new_handler(allocation_failure)) return 21;
    try { ::operator new(impossible); return 22; } catch (const std::bad_alloc&) {}
    if (attempts != 1 || std::get_new_handler()) return 23;
    try { ::operator new(impossible); return 24; } catch (const std::bad_alloc&) {}
    void* small = ::operator new(16);
    if (!small) return 25;
    ::operator delete(small);
    {
        auto original = saved();
        auto copy = original;
        original = nullptr;
        try { std::rethrow_exception(copy); return 26; }
        catch (const Aligned& a) {
            if (a.value != 73 || reinterpret_cast<unsigned long long>(&a) % 64) return 27;
        }
    }
    if (observe(0) != 17 || drops != 1) return 1;
    for (int n = 1; n <= 10; ++n)
        if (observe(n) != n) return 10 + n;
    if (drops != 12) return 2;
    try { partial(); return 3; } catch (int) {}
    if (drops != 13) return 4;
    try {
        try { select_fn()(1); return 5; }
        catch (...) {
            try { produce(2); return 6; } catch (double) {}
            throw;
        }
    } catch (int v) { if (v != 31) return 7; }
    try { instance()->run(); return 8; } catch (int v) { if (v != 31) return 9; }
    return observe(0) == 17 && drops == 14 ? 0 : 20;
}
"""

with tempfile.TemporaryDirectory() as out:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=out, timeout=60)

    for name, body in (("producer", producer), ("middle", middle), ("consumer", consumer)):
        Path(out, name + ".cpp").write_text(header + body)

    previous = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            objects = []
            for name in ("producer", "middle", "consumer"):
                run(*common, opt, name + ".cpp", "-o", name + ".obj")
                objects.append(name + ".obj")
            for order in (objects, objects[::-1]):
                run("clang-cl", "/nologo", "-fuse-ld=lld", *order, "/Fecheck.exe",
                    "/link", "/defaultlib:libcmt", "/defaultlib:oldnames", "/defaultlib:kernel32")
                run(Path(out, "check.exe"))
            print(opt, "separate Win64 exception checks passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(previous)

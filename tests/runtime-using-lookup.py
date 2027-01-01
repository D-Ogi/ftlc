"""Late imports must not change name lookup inside the compiler's bundled math code."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
extern "C" int ilogb(double);
extern "C" int ilogbl(long double);
inline int ilogb(long double x) { return ::ilogbl(x); }
namespace app {
struct Number { explicit Number(double); };
int ilogb(const Number&) { return 81; }
}
namespace math_api { using app::ilogb; }
using namespace math_api;
int app_call(const app::Number& n) { return math_api::ilogb(n); }
int c_call(long double x) { return ::ilogb(x); }
namespace base { int read() { return 5; } }
namespace middle { using namespace base; }
namespace outer {
using namespace middle;
int app_lookup() { return read(); }
template<class T> int deferred(T x) { return read() + x; }
int use_template() { return deferred(2); }
}
"""
with tempfile.TemporaryDirectory() as temp:
    Path(temp, "math.cpp").write_text(source)
    for std in ["c++17", "c++20"]:
        for flags in [[], ["-nostdinc++"]]:
            sp.run([compiler, "--cache=off", "-std=" + std, *flags, "-c",
                    "math.cpp", "-o", "math.obj"], check=True, cwd=temp, timeout=30)
            print(std, flags, "math library and ordinary imports passed")

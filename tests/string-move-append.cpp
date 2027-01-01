// Check FTLC's built-in string operations in C++20 with -O0, -Os and -O3.
#include <numeric>
#include <string>
#include <utility>
#include <vector>

using std::string;

static int calls;
static string suffix() {
    ++calls;
    return string(17, 'q');
}
static char last(int fail) {
    ++calls;
    if (fail) throw 3;
    return '!';
}
static string joined(string a, const string& b) {
    return std::move(a) + b;
}

int main(int argc, char**) {
    for (int n : {0, 1, 7, 14, 15, 16, 17, 22, 23, 24, 31, 32, 63, 512, 1000, 65536}) {
        string b(n, 'b'), s = b, q(17, 'q'), t("a\0b", 3);
        string both = b;
        both.append(t);
        s = std::move(s) + t;
        if (s != both || t.size() != 3 || t[1]) return 1;
        s = b;
        s = std::move(s) + q + t;
        string expected = b;
        expected.append(q).append(t);
        if (s != expected) return 2;
        calls = 0;
        s = b;
        s = std::move(s) + suffix();
        if (calls != 1 || s != b + q) return 3;
        s = b;
        s = std::move(s) + last(0);
        if (calls != 2 || s != b + "!") return 4;
        s = b;
        s = std::move(s) + s;
        if (s != b + b) return 5;
        s = b;
        const char* p = s.c_str() + n / 2;
        s = std::move(s) + p;
        if (s != b + b.substr(n / 2)) return 6;
        s = b;
        const string& fixed = s;
        string a = std::move(fixed) + t;
        if (a != both || s != b || joined(b, t) != both) return 7;
        std::vector<string> v{b, q, t};
        if (std::accumulate(v.begin(), v.end(), string()) != expected) return 8;
        v[0] = std::move(v[0]) + v[2];
        if (v[0] != both || v[2] != t) return 9;
    }
    string s(1000, 'x'), t = "!", target = "unchanged";
    calls = 0;
    try {
        target = std::move(s) + t + last(argc);
        return 10;
    } catch (int value) {
        if (value != 3 || calls != 1 || target != "unchanged") return 11;
    }
    // A performance invariant for this implementation, not a C++ requirement.
    string large(1000, 'x');
    large.reserve(2000);
    const char* storage = large.data();
    large = std::move(large) + t;
    if (large.size() != 1001 || large[1000] != '!') return 12;
    if (large.data() != storage) return 13;
    return 0;
}

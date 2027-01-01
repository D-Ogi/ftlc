// Narrow standard output for FTLC Win64 objects with the Microsoft CRT.
#if !defined(_WIN64) || !defined(_M_X64)
#error This file requires Windows x64
#endif
#include <cstdio>
#include <iostream>

extern "C" FILE* __acrt_iob_func(unsigned);

namespace {
class Output : public std::streambuf {
    unsigned index;
public:
    explicit Output(unsigned i) : index(i) {}
    FILE* file() const { return index == 1 ? stdout : stderr; }
    int overflow(int c) override {
        if (c == -1) return sync();
        unsigned char byte = static_cast<unsigned char>(c);
        return ::fwrite(&byte, 1, 1, file()) == 1 ? byte : -1;
    }
    std::streamsize xsputn(const char* s, std::streamsize n) override {
        return n > 0 ? static_cast<std::streamsize>(::fwrite(s, 1, n, file())) : 0;
    }
    int sync() override { return ::fflush(file()) == 0 ? 0 : -1; }
};
Output out(1);
Output err(2);
}
extern "C" {
std::ostream __ftlc_win64_cout(&out);
std::ostream __ftlc_win64_cerr(&err, std::ostream::__std_err{&__ftlc_win64_cout});
std::ostream __ftlc_win64_clog(&err);
}

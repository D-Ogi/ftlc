// MIT License, see LICENSE
// Check transfer of heap buffers at co_await and co_return in the native runtime.
#include <coroutine>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using std::string;
using std::vector;
using std::uintptr_t;

static int alive, resumes;
static uintptr_t before_return, before_resume, after_resume;

struct Guard {
    Guard() { ++alive; }
    ~Guard() { --alive; }
};

template<class T>
struct Task {
    struct promise_type {
        T result;
        uintptr_t received = 0;
        bool failed = false;
        Task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_never initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_value(T x) {
            received = (uintptr_t)x.data();
            result = std::move(x);
        }
        void unhandled_exception() { failed = true; }
    };
    std::coroutine_handle<promise_type> h;
    ~Task() { h.destroy(); }
};

template<class T>
struct Read {
    bool wait;
    bool await_ready() const { return !wait; }
    void await_suspend(std::coroutine_handle<>) {}
    T await_resume() {
        ++resumes;
        T value(4096, 65);
        before_resume = (uintptr_t)value.data();
        return value;
    }
};

template<class T> Task<T> transfer(bool wait) {
    Guard guard;
    T v = co_await Read<T>{wait};
    after_resume = (uintptr_t)v.data();
    v[3] = 66;
    before_return = (uintptr_t)v.data();
    co_return (v);
}

Task<string> by_ref(string& source) { co_return source; }
Task<string> by_const(const string& source) { co_return source; }
Task<string> by_value(string source) {
    before_return = (uintptr_t)source.data();
    co_return source;
}
Task<string> by_const_local() {
    const string source(4096, 'z');
    before_return = (uintptr_t)source.data();
    co_return source;
}

Task<string> by_rvalue(string&& src) {
    before_return = (uintptr_t)src.data();
    co_return src;
}

struct Borrow {
    string& text;
    bool await_ready() const { return false; }
    void await_suspend(std::coroutine_handle<>) {}
    string& await_resume() { return text; }
};
Task<string> copy_after_wait(string& source) {
    string local = co_await Borrow{source};
    local[0] = 'x';
    co_return local;
}

struct Fail {
    bool await_ready() const { return false; }
    void await_suspend(std::coroutine_handle<>) {}
    string await_resume() { throw 17; }
};
Task<string> fail_after_wait() {
    Guard guard;
    string s = co_await Fail{};
    co_return s;
}

struct ReadGuards {
    bool await_ready() const { return true; }
    void await_suspend(std::coroutine_handle<>) {}
    vector<Guard> await_resume() { return vector<Guard>(3); }
};
Task<string> hold_until_cancel() {
    auto guards = co_await ReadGuards{};
    co_await std::suspend_always{};
    co_return string(guards.size(), 'a');
}

template<class T> int check(bool wait) {
    resumes = 0;
    auto job = transfer<T>(wait);
    if (wait) {
        if (job.h.done() || alive != 1 || resumes) return 1;
        job.h.resume();
    }
    auto& p = job.h.promise();
    if (!job.h.done() || p.failed || alive || resumes != 1) return 2;
    if (p.result.size() != 4096 || p.result[3] != 66 || p.result[4095] != 65) return 3;
    if (before_return != p.received) return 4;
    if (before_resume != after_resume) return 5;
    return 0;
}

int main() {
    string src(4096, 'q');
    auto a = by_ref(src);
    auto b = by_const(src);
    if (src.size() != 4096 || a.h.promise().result != src || b.h.promise().result != src) return 6;
    auto c = by_const_local();
    if (c.h.promise().received == before_return || c.h.promise().result != string(4096, 'z')) return 7;
    { auto cancelled = transfer<string>(true); }
    if (alive) return 8;
    for (bool wait : {false, true}) {
        if (int r = check<string>(wait)) return 10 + r;
        if (int r = check<vector<int>>(wait)) return 20 + r;
    }
    auto d = by_value(src);
    if (d.h.promise().result != src || src.size() != 4096) return 31;
    if (d.h.promise().received != before_return) return 32;
    auto address = src.data();
    auto e = copy_after_wait(src);
    if (e.h.done()) return 33;
    e.h.resume();
    if (!e.h.done() || e.h.promise().result.size() != 4096 ||
        e.h.promise().result[0] != 'x' || src != string(4096, 'q') || address != src.data()) return 34;
    auto err = fail_after_wait();
    if (err.h.done() || alive != 1) return 35;
    err.h.resume();
    if (!err.h.done() || !err.h.promise().failed || alive) return 36;
    {
        auto held = hold_until_cancel();
        if (held.h.done() || alive != 3) return 38;
    }
    if (alive) return 39;
    auto f = by_rvalue(std::move(src));
    if (f.h.promise().received != before_return || f.h.promise().result != string(4096, 'q')) return 37;
    return 0;
}

// MIT License, see LICENSE
#include <forward_list>
#include <iterator>
#include <list>
#include <ranges>
#include <vector>

static int steps;
struct Cursor {
    using value_type = int;
    using difference_type = long;
    using iterator_category = std::bidirectional_iterator_tag;
    using iterator_concept = std::bidirectional_iterator_tag;
    int* p;
    int& operator*() const { return *p; }
    Cursor& operator++() { ++steps; ++p; return *this; }
    Cursor& operator--() { --p; return *this; }
    Cursor operator++(int) { auto old = *this; ++*this; return old; }
    Cursor operator--(int) { auto old = *this; --*this; return old; }
    friend bool operator==(Cursor a, Cursor b) { return a.p == b.p; }
};

struct Source {
    int* ptr;
    unsigned long n;
    Cursor begin() const { return {ptr}; }
    Cursor end() const { return {ptr + n}; }
    void clear() { n = 0; }
    unsigned long size() const { return n; }
};

// The live container uses member begin/end even when ADL finds a different range.
static Cursor begin(Source& s) { return s.end(); }
static Cursor end(Source& s) { return s.end(); }

int main() {
    int a[] = {4, 7, 9, 13};
    Source src{a, 3};
    auto items = std::views::enumerate(src);
    auto first = items.begin();
    auto last = items.end();
    if (first.index() != 0 || last.index() != 3 || items.size() != 3) return 1;
    if (steps) return 2;
    if (first == last) return 13;
    src.n = 4;
    auto it = items.end();
    if (it.index() != 4 || (--it).index() != 3 || items.size() != 4 || steps) return 3;
    auto [i, x] = *it;
    if (i != 3 || x != 13) return 4;
    x = 33;
    if (a[3] != 33) return 5;
    src.clear();
    if (items.begin() != items.end() || items.size() || steps) return 6;

    std::list<int> l = {5, 6};
    auto live = l | std::views::enumerate;
    l.push_front(2);
    if (live.size() != 3 || live.end().index() != 3) return 7;
    l.pop_back();
    auto [k, y] = *--live.end();
    if (k != 1 || y != 5) return 8;
    const auto& cl = l;
    if (std::views::enumerate(cl).end().index() != 2) return 9;
    l.clear();
    if (live.begin() != live.end() || live.size() != 0) return 10;

    std::forward_list<int> f = {3, 5, 8};
    int sum = 0;
    for (auto [j, value] : std::views::enumerate(f)) sum += j * value;
    if (sum != 21) return 11;
    std::vector<int> v = {1, 2, 3};
    auto random = std::views::enumerate(v);
    v.push_back(4);
    if (random.end() - random.begin() != 4 || random.size() != 4) return 12;
    return 0;
}

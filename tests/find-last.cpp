// MIT License, see LICENSE
#include <algorithm>
#include <forward_list>
#include <iterator>
#include <list>
#include <ranges>

static int increments, decrements, lazy_accesses;

template<bool lazy>
struct Cursor {
    using value_type = int;
    using difference_type = long;
    using iterator_category = std::bidirectional_iterator_tag;
    using iterator_concept = std::bidirectional_iterator_tag;
    static constexpr bool __ftl_lazy_v = lazy;
    int* p;
    bool unresolved = false;
    int& operator*() const { return *p; }
    Cursor& operator++() { ++increments; ++p; return *this; }
    Cursor& operator--() {
        if (unresolved) ++lazy_accesses;
        ++decrements;
        --p;
        return *this;
    }
    Cursor operator++(int) { auto old = *this; ++*this; return old; }
    Cursor operator--(int) { auto old = *this; --*this; return old; }
    friend bool operator==(Cursor a, Cursor b) { return a.p == b.p; }
};

struct End {
    int* p;
    friend bool operator==(Cursor<false> a, End e) { return a.p == e.p; }
};

int main() {
    int xs[] = {7, 4, 3, 7};
    using It = Cursor<false>;
    using Lazy = Cursor<true>;
    static_assert(std::bidirectional_iterator<It>);
    auto tail = std::ranges::find_last(It{xs}, It{xs + 4}, 7);
    if (tail.begin().p != xs + 3 || tail.end().p != xs + 4 || decrements != 1) return 1;
    if (increments != 0) return 2;
    auto lazy = std::ranges::find_last(Lazy{xs}, Lazy{xs + 4, true}, 4);
    if (lazy.begin().p != xs + 1 || lazy.end().p != xs + 4 || lazy.end().unresolved || lazy_accesses) return 3;
    auto mixed = std::ranges::find_last_if_not(It{xs}, End{xs + 4}, [](int i) { return i == 7; });
    if (mixed.begin().p != xs + 2 || mixed.end().p != xs + 4) return 4;
    std::list<int> values = {1, 2, 4, 5};
    auto r = std::ranges::find_last_if(values, [](int x) { return x == 8; }, [](int x) { return x * 2; });
    if (r.begin() == values.end() || *r.begin() != 4 || r.end() != values.end()) return 5;
    if (!std::ranges::find_last(values, 3).empty()) return 6;
    values.clear();
    if (!std::ranges::find_last(values, 1).empty()) return 7;
    std::forward_list<int> forward = {1, 2, 1, 8};
    auto hit = std::ranges::find_last(forward, 1);
    if (hit.empty() || *hit.begin() != 1 || std::ranges::distance(hit) != 2) return 8;
    auto first = std::ranges::find_last(xs, xs + 3, 7);
    if (first.begin() != xs || first.end() != xs + 3) return 9;
    return 0;
}

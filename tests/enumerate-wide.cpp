// MIT License, see LICENSE
// Exercise a 64-bit index with a generated sequence, including on LLP64.
#include <iterator>
#include <ranges>

struct Counter {
    using value_type = long long;
    using difference_type = long long;
    using iterator_category = std::bidirectional_iterator_tag;
    using iterator_concept = std::bidirectional_iterator_tag;
    long long n;
    long long operator*() const { return n; }
    Counter& operator++() { ++n; return *this; }
    Counter& operator--() { --n; return *this; }
    Counter operator++(int) { auto old = *this; ++*this; return old; }
    Counter operator--(int) { auto old = *this; --*this; return old; }
    friend bool operator==(Counter a, Counter b) { return a.n == b.n; }
};

struct Sequence {
    long long count;
    Counter begin() const { return {0}; }
    Counter end() const { return {count}; }
    void clear() { count = 0; }
    unsigned long long size() const { return count; }
};

int main() {
    Sequence s{(1LL << 31) + 3};
    auto items = std::views::enumerate(s);
    if (items.end().index() != s.count) return 1;
    s.count += 1LL << 31;
    if (items.size() != s.size()) return 2;
    auto last = items.end();
    if (last.index() != s.count) return 3;
    auto [i, x] = *--last;
    return i == s.count - 1 && x == i ? 0 : 4;
}

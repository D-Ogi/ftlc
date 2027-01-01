// Compile as C++20. With -DTEST_DANGLING this file must be rejected.
#include <array>
#include <utility>

struct Item {
    int value;
    constexpr explicit Item(int i) : value(i) {}
};

template <std::size_t... I>
constexpr int check(std::index_sequence<I...>, bool first) {
    std::array<Item, sizeof...(I)> items = {{Item(int(I) + 1)...}};
    const Item& last = first ? Item(5) : Item(6);
    const int& member = Item(17).value;
    int sum = 0;
    for (auto& i : items) sum += i.value;
    return sum + last.value + member;
}

static_assert(check(std::make_index_sequence<7>{}, true) == 50);
static_assert(check(std::make_index_sequence<8>{}, false) == 59);
static_assert(check(std::make_index_sequence<9>{}, true) == 67);
static_assert(check(std::make_index_sequence<256>{}, false) == 32919);

#ifdef TEST_DANGLING
constexpr const Item& borrowed(const Item& x) { return x; }
constexpr int expired() {
    const Item& x = (Item(0), Item(1), Item(2), Item(3), Item(4), Item(5),
                     Item(6), Item(7), Item(8), borrowed(Item(9)));
    return x.value;
}
static_assert(expired() == 9);
#endif

int main() { return check(std::make_index_sequence<9>{}, false) != 68; }

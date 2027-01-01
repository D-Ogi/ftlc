// Model a header of an external standard library with -nostdinc++.
namespace std {
template<class T> constexpr bool enabled = sizeof(T) == 4;
template<class T, bool = enabled<T>> struct Trait {
    using type = T;
    static constexpr int value = sizeof(T);
};
template<class T> using Word = typename Trait<T>::type;
template<class T> constexpr int width = Trait<T>::value;
template<class T> struct Wrapper : Trait<T> {};
template<class T> concept HasWord = requires { typename Trait<T>::type; };
template<class T> requires enabled<T>
constexpr int measure(Word<T> arg) {
    return width<T> + sizeof(arg);
}
}

static_assert(sizeof(std::Word<int>) == 4);
static_assert(std::width<short> == 2);
static_assert(std::Wrapper<int>::value == 4);
static_assert(std::HasWord<int>);
static_assert(std::measure<int>(1) == 8);

#ifdef TEST_LEAK
using Outside = Trait<int>;
#endif

#ifdef TEST_CALLER
namespace std {
template<class T> struct Internal {};
}
template<class T, class U = Internal<T>> struct Global { U value; };
namespace std {
template<class T> int caller() { return sizeof(::Global<T>); }
}
int result = std::caller<int>();
#endif

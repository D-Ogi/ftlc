using Size = __SIZE_TYPE__;
static_assert(__is_same(decltype(sizeof(int)), Size));
static_assert(__is_same(decltype(alignof(double)), Size));
static_assert(__is_same(decltype(__STDCPP_DEFAULT_NEW_ALIGNMENT__), Size));
static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ == EXPECT_ALIGN);
template<class... Ts> constexpr bool pack_size = __is_same(decltype(sizeof...(Ts)), Size);
static_assert(pack_size<int, short>);
template<class T> constexpr T greater(T a, T b) { return a > b ? a : b; }
template<class T> constexpr Size required = greater(alignof(T), __STDCPP_DEFAULT_NEW_ALIGNMENT__);
struct alignas(64) Wide { int field; };
static_assert(required<int> == EXPECT_ALIGN);
static_assert(required<Wide> == 64);

// Variable-length arrays are accepted as an extension.
void variable_length(int n) {
    int a[n];
    static_assert(__is_same(decltype(sizeof(a)), __SIZE_TYPE__));
    static_assert(__is_same(decltype(sizeof(int[n])), __SIZE_TYPE__));
}

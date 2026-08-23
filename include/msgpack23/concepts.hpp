#pragma once

#include <concepts>
#include <cstdint>
#include <ranges>
#include <type_traits>
#include <variant>

namespace msgpack23 {
template<typename T>
concept MapLike = requires(T t, const typename T::key_type& k) {
    typename T::key_type;
    typename T::mapped_type;
    typename T::size_type;
    typename T::allocator_type;
    typename T::iterator;
    typename T::const_iterator;

    { t[k] } -> std::same_as<typename T::mapped_type&>;
    { t.size() } -> std::same_as<typename T::size_type>;
    { t.begin() } -> std::same_as<typename T::iterator>;
    { t.end() } -> std::same_as<typename T::iterator>;
    { t.cbegin() } -> std::same_as<typename T::const_iterator>;
    { t.cend() } -> std::same_as<typename T::const_iterator>;
};

template<typename T>
concept CollectionLike = requires(T t) {
    typename T::value_type;
    typename T::size_type;
    typename T::iterator;
    typename T::const_iterator;

    { t.size() } -> std::same_as<typename T::size_type>;
    { t.begin() } -> std::same_as<typename T::iterator>;
    { t.end() } -> std::same_as<typename T::iterator>;
    { t.cbegin() } -> std::same_as<typename T::const_iterator>;
    { t.cend() } -> std::same_as<typename T::const_iterator>;
};

template<typename T>
concept EmplaceAvailable = requires(T t, typename T::value_type val) { t.emplace_back(val); };

template<typename T>
concept EnumLike = std::is_enum_v<T>;

template<typename T>
struct is_variant : std::false_type {};

template<typename... Types>
struct is_variant<std::variant<Types...>> : std::true_type {};

template<typename T>
inline constexpr bool is_variant_v = is_variant<T>::value;

template<typename T>
concept VariantLike = is_variant_v<T>;

template<typename T>
concept ByteType = std::same_as<T, std::byte> or std::same_as<T, char> or
    std::same_as<T, unsigned char> or std::same_as<T, std::uint8_t> or std::same_as<T, std::int8_t>;

template<typename T>
concept Container = requires(T b) { typename T::value_type; } && ByteType<typename T::value_type>;

template<typename T>
concept SpanConvertible = std::ranges::contiguous_range<T> && std::ranges::sized_range<T> &&
    ByteType<std::remove_const_t<std::ranges::range_value_t<T>>>;

}  // namespace msgpack23

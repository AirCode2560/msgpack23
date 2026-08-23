#pragma once

#include <bit>
#include <concepts>

namespace msgpack23 {

template<std::integral T>
[[nodiscard]] constexpr T to_big_endian(T const value) noexcept {
    if constexpr (std::endian::native == std::endian::little) {
        return std::byteswap(value);
    } else {
        return value;
    }
}

template<std::integral T>
[[nodiscard]] constexpr T from_big_endian(T const value) noexcept {
    return to_big_endian(value);
}
}  // namespace msgpack23

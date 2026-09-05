#pragma once

#include <chrono>
#include <expected>
#include <limits>
#include <vector>

#include "concepts.hpp"
#include "constants.hpp"
#include "endian.hpp"
#include "pack_error.hpp"

namespace msgpack23 {

template<typename T>
class CountingInserter final {
   public:
    using difference_type = std::ptrdiff_t;

    constexpr explicit CountingInserter(std::size_t& size) : size_(std::addressof(size)) {}

    constexpr CountingInserter& operator=(T const& value) {
        ++*size_;
        return *this;
    }

    constexpr CountingInserter& operator=(T&& value) {
        ++*size_;
        return *this;
    }

    [[nodiscard]] constexpr CountingInserter& operator*() { return *this; }

    constexpr CountingInserter& operator++() { return *this; }

    constexpr CountingInserter operator++(int) { return *this; }

   private:
    std::size_t* size_{};
};

template<ByteType B, std::output_iterator<B> Iter>
class Packer final {
   public:
    template<typename T, typename... Ts>
    PackResult<void> pack(T first, Ts... rest) {
        return pack_type(first).and_then([&] {
            if constexpr (sizeof...(rest) > 0) {
                return pack(rest...);
            } else {
                return PackResult<void>{};
            }
        });
    }

    template<typename... Ts>
    PackResult<void> pack_as_array(Ts const&... args) {
        return pack_array_header(sizeof...(Ts)).and_then([&] {
            if constexpr (sizeof...(Ts) > 0) {
                return pack(args...);
            } else {
                return PackResult<void>{};
            }
        });
    }

    [[nodiscard]] explicit Packer(Iter store) : store_{store} {}

   private:
    Iter store_;

    void emplace_constant(FormatConstants const& value) {
        *store_++ = static_cast<B>(std::to_underlying(value));
    }

    template<std::integral T>
    void emplace_integral(T const& value) {
        auto const serialize_value = to_big_endian(value);
        auto const bytes = std::bit_cast<std::array<B, sizeof(serialize_value)>>(serialize_value);
        std::copy(bytes.begin(), bytes.end(), store_);
    }

    template<std::integral T>
    void emplace_combined(FormatConstants const& constant, T const& value) {
        emplace_constant(constant);
        emplace_integral<T>(value);
    }

    [[nodiscard]] PackResult<void> pack_map_header(std::size_t const n) {
        if (n < 16) {
            constexpr auto size_mask = static_cast<B>(0b10000000);
            *store_++ = static_cast<B>(n) | size_mask;
        } else if (n <= std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::map16, static_cast<std::uint16_t>(n));
        } else if (n <= std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::map32, static_cast<std::uint32_t>(n));
        } else {
            return std::unexpected(PackError::size_out_of_range);
        }
        return {};
    }

    [[nodiscard]] PackResult<void> pack_array_header(std::size_t const n) {
        if (n < 16) {
            constexpr auto size_mask = static_cast<B>(0b10010000);
            *store_++ = static_cast<B>(n) | size_mask;
        } else if (n <= std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::array16, static_cast<std::uint16_t>(n));
        } else if (n <= std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::array32, static_cast<std::uint32_t>(n));
        } else {
            return std::unexpected(PackError::size_out_of_range);
        }
        return {};
    }

    [[nodiscard]] PackResult<void> pack_string_header(std::size_t const n) {
        if (n < 32) {
            *store_++ = static_cast<B>(n) | static_cast<B>(0b10100000);
        } else if (n <= std::numeric_limits<std::uint8_t>::max()) {
            emplace_constant(FormatConstants::str8);
            *store_++ = static_cast<B>(n);
        } else if (n <= std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::str16, static_cast<std::uint16_t>(n));
        } else if (n <= std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::str32, static_cast<std::uint32_t>(n));
        } else {
            return std::unexpected(PackError::size_out_of_range);
        }
        return {};
    }

    [[nodiscard]] PackResult<void> pack_binary_header(std::size_t const n) {
        if (n <= std::numeric_limits<std::uint8_t>::max()) {
            emplace_constant(FormatConstants::bin8);
            *store_++ = static_cast<B>(n);
        } else if (n <= std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::bin16, static_cast<std::uint16_t>(n));
        } else if (n <= std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::bin32, static_cast<std::uint32_t>(n));
        } else {
            return std::unexpected(PackError::size_out_of_range);
        }
        return {};
    }

    [[nodiscard]] PackResult<void> pack_extension_header(std::size_t const n) {
        if (n == 1) {
            emplace_constant(FormatConstants::fixext1);
        } else if (n == 2) {
            emplace_constant(FormatConstants::fixext2);
        } else if (n == 4) {
            emplace_constant(FormatConstants::fixext4);
        } else if (n == 8) {
            emplace_constant(FormatConstants::fixext8);
        } else if (n == 16) {
            emplace_constant(FormatConstants::fixext16);
        } else if (n <= std::numeric_limits<std::uint8_t>::max()) {
            emplace_combined(FormatConstants::ext8, static_cast<std::uint8_t>(n));
        } else if (n <= std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::ext16, static_cast<std::uint16_t>(n));
        } else if (n <= std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::ext32, static_cast<std::uint32_t>(n));
        } else {
            return std::unexpected(PackError::size_out_of_range);
        }
        return {};
    }

    template<CollectionLike T>
        requires MapLike<T> && (!EnumLike<T>)
    PackResult<void> pack_type(T const& value) {
        return pack_map_header(value.size()).and_then([&] {
            for (auto const& item : value) {
                auto result = pack_type(std::get<0>(item)).and_then([&] {
                    return pack_type(std::get<1>(item));
                });
                if (!result) {
                    return result;
                }
            }
            return PackResult<void>{};
        });
    }

    template<CollectionLike T>
        requires(!MapLike<T>) && (!EnumLike<T>)
    PackResult<void> pack_type(T const& value) {
        return pack_array_header(value.size()).and_then([&] {
            for (auto const& item : value) {
                auto result = pack_type(item);
                if (!result) {
                    return result;
                }
            }
            return PackResult<void>{};
        });
    }

    template<EnumLike T>
    PackResult<void> pack_type(T const& value) {
        return pack_type(std::to_underlying(value));
    }

    template<typename T>
        requires VariantLike<T>
    PackResult<void> pack_type(T const& value) {
        std::size_t size = 0;

        auto result = std::visit(
            [this, &size](auto const& arg) {
                auto const inserter = CountingInserter<B>{size};
                Packer<B, CountingInserter<B>> packer{inserter};
                return packer.pack(arg);
            },
            value
        );

        return result.and_then([&] {
            auto const index = value.index();
            if (index > 127) {
                return PackResult<void>{std::unexpected(PackError::invalid_variant_index)};
            }
            return pack_extension_header(size).and_then([&] {
                emplace_integral(static_cast<std::int8_t>(index));
                return std::visit([this](auto const& arg) { return pack(arg); }, value);
            });
        });
    }

    template<typename T>
        requires(!std::integral<T>) && (!CollectionLike<T>) && (!MapLike<T>) && (!EnumLike<T>) &&
        (!VariantLike<T>)
    PackResult<void> pack_type(T const& value) {
        return value.pack(*this);
    }

    template<typename Clock, typename Duration>
    PackResult<void> pack_type(std::chrono::time_point<Clock, Duration> const& value) {
        auto const count = static_cast<std::int64_t>(value.time_since_epoch().count());
        constexpr auto nano_seconds_per_second = 1'000'000'000;
        constexpr auto nano_seconds_mask = 0xFFFFFFFC00000000LL;

        auto const nano_num =
            Duration::period::ratio::num * (nano_seconds_per_second / Duration::period::den);
        std::int64_t nano_seconds = count % (nano_seconds_per_second / nano_num) * nano_num;
        std::int64_t seconds{};
        if (nano_seconds < 0) {
            nano_seconds = nano_seconds_per_second + nano_seconds;
            --seconds;
        }
        seconds += count * Duration::period::num / Duration::period::den;
        if (seconds >> 34 == 0) {
            auto const data64 = static_cast<std::uint64_t>(nano_seconds) << 34 |
                static_cast<std::uint64_t>(seconds);
            if ((data64 & nano_seconds_mask) == 0) {
                emplace_constant(FormatConstants::fixext4);
                emplace_integral(static_cast<std::int8_t>(-1));
                auto const data32 = static_cast<std::uint32_t>(data64);
                emplace_integral(data32);
            } else {
                emplace_constant(FormatConstants::fixext8);
                emplace_integral(static_cast<std::int8_t>(-1));
                emplace_integral(data64);
            }
        } else {
            emplace_constant(FormatConstants::ext8);
            emplace_integral(static_cast<std::uint8_t>(12));
            emplace_integral(static_cast<std::int8_t>(-1));
            emplace_integral(static_cast<std::uint32_t>(nano_seconds));
            emplace_integral(seconds);
        }
        return {};
    }

    template<typename... Elements>
    PackResult<void> pack_type(std::tuple<Elements...> const& value) {
        return std::apply([this](auto const&... elems) { return pack(elems...); }, value);
    }

    PackResult<void> pack_type(std::int8_t const& value) {
        if (value > 31 || value < -32) {
            emplace_constant(FormatConstants::int8);
        }
        *store_++ = static_cast<B>(value);
        return {};
    }

    PackResult<void> pack_type(std::int16_t const& value) {
        if (value >= std::numeric_limits<std::int8_t>::min() &&
            value <= std::numeric_limits<std::int8_t>::max()) {
            return pack_type(static_cast<std::int8_t>(value));
        } else {
            emplace_combined(FormatConstants::int16, value);
            return {};
        }
    }

    PackResult<void> pack_type(std::int32_t const& value) {
        if (value >= std::numeric_limits<std::int16_t>::min() &&
            value <= std::numeric_limits<std::int16_t>::max()) {
            return pack_type(static_cast<std::int16_t>(value));
        } else {
            emplace_combined(FormatConstants::int32, value);
            return {};
        }
    }

    PackResult<void> pack_type(std::int64_t const& value) {
        if (value >= std::numeric_limits<std::int32_t>::min() &&
            value <= std::numeric_limits<std::int32_t>::max()) {
            return pack_type(static_cast<std::int32_t>(value));
        } else {
            emplace_combined(FormatConstants::int64, value);
            return {};
        }
    }

    PackResult<void> pack_type(std::uint8_t const& value) {
        if (value < 0x80) {
            *store_++ = static_cast<B>(value);
        } else {
            emplace_constant(FormatConstants::uint8);
            *store_++ = static_cast<B>(value);
        }
        return {};
    }

    PackResult<void> pack_type(std::uint16_t const& value) {
        if (value > std::numeric_limits<std::uint8_t>::max()) {
            emplace_combined(FormatConstants::uint16, value);
            return {};
        } else {
            return pack_type(static_cast<std::uint8_t>(value));
        }
    }

    PackResult<void> pack_type(std::uint32_t const& value) {
        if (value > std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::uint32, value);
            return {};
        } else {
            return pack_type(static_cast<std::uint16_t>(value));
        }
    }

    PackResult<void> pack_type(std::uint64_t const& value) {
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::uint64, value);
            return {};
        } else {
            return pack_type(static_cast<std::uint32_t>(value));
        }
    }

    PackResult<void> pack_type(std::nullptr_t const&) {
        emplace_constant(FormatConstants::nil);
        return {};
    }

    PackResult<void> pack_type(bool const& value) {
        if (value) {
            emplace_constant(FormatConstants::true_bool);
        } else {
            emplace_constant(FormatConstants::false_bool);
        }
        return {};
    }

    PackResult<void> pack_type(float const& value) {
        emplace_combined(FormatConstants::float32, std::bit_cast<std::uint32_t>(value));
        return {};
    }

    PackResult<void> pack_type(double const& value) {
        emplace_combined(FormatConstants::float64, std::bit_cast<std::uint64_t>(value));
        return {};
    }

    PackResult<void> pack_type(std::string const& value) {
        return pack_string_header(value.size()).transform([&] {
            auto const* src = reinterpret_cast<B const*>(value.data());
            if constexpr (requires { store_.write(src, value.size()); }) {
                store_.write(src, value.size());
            } else {
                std::copy(src, src + value.size(), store_);
            }
        });
    }

    PackResult<void> pack_type(std::vector<B> const& value) {
        return pack_binary_header(value.size()).transform([&] {
            auto const* src = reinterpret_cast<B const*>(value.data());
            if constexpr (requires { store_.write(src, value.size()); }) {
                store_.write(src, value.size());
            } else {
                std::copy(src, src + value.size(), store_);
            }
        });
    }

    template<std::size_t E>
    PackResult<void> pack_type(std::span<B const, E> const& value) {
        return pack_binary_header(value.size()).transform([&] {
            auto const* src = reinterpret_cast<B const*>(value.data());
            if constexpr (requires { store_.write(src, value.size()); }) {
                store_.write(src, value.size());
            } else {
                std::copy(src, src + value.size(), store_);
            }
        });
    }

    template<std::integral T>
        requires(!std::same_as<T, bool>) && (!std::same_as<T, std::int8_t>) &&
        (!std::same_as<T, std::int16_t>) && (!std::same_as<T, std::int32_t>) &&
        (!std::same_as<T, std::int64_t>) && (!std::same_as<T, std::uint8_t>) &&
        (!std::same_as<T, std::uint16_t>) && (!std::same_as<T, std::uint32_t>) &&
        (!std::same_as<T, std::uint64_t>)
    PackResult<void> pack_type(T const& value) {
        if constexpr (std::signed_integral<T>) {
            return pack_type(static_cast<std::int64_t>(value));
        } else {
            return pack_type(static_cast<std::uint64_t>(value));
        }
    }
};

template<typename Container>
    requires ByteType<typename Container::value_type>
Packer(std::back_insert_iterator<Container>)
    -> Packer<typename Container::value_type, std::back_insert_iterator<Container>>;

template<typename Iter>
    requires requires { typename Iter::value_type; } && ByteType<typename Iter::value_type> &&
    std::output_iterator<Iter, typename Iter::value_type>
Packer(Iter) -> Packer<typename Iter::value_type, Iter>;

template<typename T, typename P>
concept PackableObject = requires(T t, P p) {
    { t.pack(p) } -> std::same_as<PackResult<void>>;
};

template<ByteType B, std::output_iterator<B> Iter, PackableObject<Packer<B, Iter>> T>
PackResult<void> pack(Iter iterator, T const& obj) {
    Packer<B, Iter> packer{iterator};
    return obj.pack(packer);
}

template<
    Container C, PackableObject<Packer<typename C::value_type, std::back_insert_iterator<C>>> T>
PackResult<void> pack(std::back_insert_iterator<C> iterator, T const& obj) {
    return pack<typename C::value_type, std::back_insert_iterator<C>, T>(iterator, obj);
}
}  // namespace msgpack23

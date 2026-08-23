#pragma once

#include <chrono>
#include <limits>
#include <vector>

#include "concepts.hpp"
#include "constants.hpp"
#include "endian.hpp"

namespace msgpack23 {

template<typename T>
class counting_inserter final {
   public:
    using difference_type = std::ptrdiff_t;

    constexpr explicit counting_inserter(std::size_t& size) : size_(std::addressof(size)) {}

    constexpr counting_inserter& operator=(const T& value) {
        ++*size_;
        return *this;
    }

    constexpr counting_inserter& operator=(T&& value) {
        ++*size_;
        return *this;
    }

    [[nodiscard]] constexpr counting_inserter& operator*() { return *this; }

    constexpr counting_inserter& operator++() { return *this; }

    constexpr counting_inserter operator++(int) { return *this; }

   private:
    std::size_t* size_{};
};

template<ByteType B, std::output_iterator<B> Iter>
class Packer final {
   public:
    template<typename... Types>
    void pack(Types const&... args) {
        (pack_type(args), ...);
    }

    template<typename... Types>
    void pack_as_array(Types const&... args) {
        if (!pack_array_header(sizeof...(Types))) {
            throw std::length_error("Array is too long to be serialized.");
        }
        (pack_type(args), ...);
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

    [[nodiscard]] bool pack_map_header(std::size_t const n) {
        if (n < 16) {
            constexpr auto size_mask = static_cast<B>(0b10000000);
            *store_++ = static_cast<B>(n) | size_mask;
        } else if (n < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::map16, static_cast<std::uint16_t>(n));
        } else if (n < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::map32, static_cast<std::uint32_t>(n));
        } else {
            return false;
        }
        return true;
    }

    [[nodiscard]] bool pack_array_header(std::size_t const n) {
        if (n < 16) {
            constexpr auto size_mask = static_cast<B>(0b10010000);
            *store_++ = static_cast<B>(n) | size_mask;
        } else if (n < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::array16, static_cast<std::uint16_t>(n));
        } else if (n < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::array32, static_cast<std::uint32_t>(n));
        } else {
            return false;
        }
        return true;
    }

    template<CollectionLike T>
        requires MapLike<T> and (!EnumLike<T>)
    void pack_type(T const& value) {
        if (!pack_map_header(value.size())) {
            throw std::length_error("Map is too long to be serialized.");
        }
        for (auto const& item : value) {
            pack_type(std::get<0>(item));
            pack_type(std::get<1>(item));
        }
    }

    template<CollectionLike T>
        requires(!MapLike<T>) and (!EnumLike<T>)
    void pack_type(T const& value) {
        if (!pack_array_header(value.size())) {
            throw std::length_error("Collection is too long to be serialized.");
        }
        for (auto const& item : value) {
            pack_type(item);
        }
    }

    template<EnumLike T>
    void pack_type(T const& value) {
        pack_type(std::to_underlying(value));
    }

    template<typename T>
        requires VariantLike<T>
    void pack_type(T const& value) {
        std::size_t size = 0;
        std::visit(
            [this, &size](auto const& arg) {
                const auto inserter = counting_inserter<B>{size};
                Packer<B, counting_inserter<B>> packer{inserter};
                packer.pack(arg);
            },
            value
        );

        auto const index = static_cast<std::int8_t>(value.index());
        if (index > 127) {
            throw std::overflow_error("Variant index is to large to be serialized.");
        }

        if (size == 1) {
            emplace_constant(FormatConstants::fixext1);
        } else if (size == 2) {
            emplace_constant(FormatConstants::fixext2);
        } else if (size == 4) {
            emplace_constant(FormatConstants::fixext4);
        } else if (size == 8) {
            emplace_constant(FormatConstants::fixext8);
        } else if (size == 16) {
            emplace_constant(FormatConstants::fixext16);
        } else if (size < std::numeric_limits<std::uint8_t>::max()) {
            emplace_combined(FormatConstants::ext8, static_cast<std::uint8_t>(size));
        } else if (size < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::ext16, static_cast<std::uint16_t>(size));
        } else if (size < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::ext32, static_cast<std::uint32_t>(size));
        } else {
            throw std::length_error("Variant is too long to be serialized.");
        }
        emplace_integral(index);
        std::visit(
            [this](auto const& arg) {
                Packer packer{store_};
                packer.pack(arg);
            },
            value
        );
    }

    template<typename T>
        requires(!CollectionLike<T>) and (!MapLike<T>) and (!EnumLike<T>) and (!VariantLike<T>)
    void pack_type(T const& value) {
        value.pack(*this);
    }

    template<typename T>
    void pack_type(std::chrono::time_point<T> const& value) {
        using duration_t = typename std::chrono::time_point<T>::duration;
        auto const count = static_cast<std::int64_t>(value.time_since_epoch().count());
        constexpr auto nano_seconds_per_second = 1'000'000'000;
        constexpr auto nano_seconds_mask = 0xFFFFFFFC00000000LL;

        auto const nano_num =
            duration_t::period::ratio::num * (nano_seconds_per_second / duration_t::period::den);
        std::int64_t nano_seconds = count % (nano_seconds_per_second / nano_num) * nano_num;
        std::int64_t seconds{};
        if (nano_seconds < 0) {
            nano_seconds = nano_seconds_per_second + nano_seconds;
            --seconds;
        }
        seconds += count * duration_t::period::num / duration_t::period::den;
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
    }

    template<typename... Elements>
    void pack_type(std::tuple<Elements...> const& value) {
        std::apply([this](auto const&... elems) { (pack_type(elems), ...); }, value);
    }

    void pack_type(std::int8_t const& value) {
        if (value > 31 or value < -32) {
            emplace_constant(FormatConstants::int8);
        }
        *store_++ = static_cast<B>(value);
    }

    void pack_type(std::int16_t const& value) {
        if (value > std::numeric_limits<std::int8_t>::min() and
            value < std::numeric_limits<std::int8_t>::max()) {
            pack_type(static_cast<std::int8_t>(value));
        } else {
            emplace_combined(FormatConstants::int16, value);
        }
    }

    void pack_type(std::int32_t const& value) {
        if (value > std::numeric_limits<std::int16_t>::min() and
            value < std::numeric_limits<std::int16_t>::max()) {
            pack_type(static_cast<std::int16_t>(value));
        } else {
            emplace_combined(FormatConstants::int32, value);
        }
    }

    void pack_type(std::int64_t const& value) {
        if (value > std::numeric_limits<std::int32_t>::min() and
            value < std::numeric_limits<std::int32_t>::max()) {
            pack_type(static_cast<std::int32_t>(value));
        } else {
            emplace_combined(FormatConstants::int64, value);
        }
    }

    void pack_type(std::uint8_t const& value) {
        if (value < 0x80) {
            *store_++ = static_cast<B>(value);
        } else {
            emplace_constant(FormatConstants::uint8);
            *store_++ = static_cast<B>(value);
        }
    }

    void pack_type(std::uint16_t const& value) {
        if (value > std::numeric_limits<std::uint8_t>::max()) {
            emplace_combined(FormatConstants::uint16, value);
        } else {
            pack_type(static_cast<std::uint8_t>(value));
        }
    }

    void pack_type(std::uint32_t const& value) {
        if (value > std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::uint32, value);
        } else {
            pack_type(static_cast<std::uint16_t>(value));
        }
    }

    void pack_type(std::uint64_t const& value) {
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::uint64, value);
        } else {
            pack_type(static_cast<std::uint32_t>(value));
        }
    }

    void pack_type(std::nullptr_t const&) { emplace_constant(FormatConstants::nil); }

    void pack_type(bool const& value) {
        if (value) {
            emplace_constant(FormatConstants::true_bool);
        } else {
            emplace_constant(FormatConstants::false_bool);
        }
    }

    void pack_type(float const& value) {
        emplace_combined(FormatConstants::float32, std::bit_cast<std::uint32_t>(value));
    }

    void pack_type(double const& value) {
        emplace_combined(FormatConstants::float64, std::bit_cast<std::uint64_t>(value));
    }

    void pack_type(std::string const& value) {
        if (value.size() < 32) {
            *store_++ = static_cast<B>(value.size()) | static_cast<B>(0b10100000);
        } else if (value.size() < std::numeric_limits<std::uint8_t>::max()) {
            emplace_constant(FormatConstants::str8);
            *store_++ = static_cast<B>(value.size());
        } else if (value.size() < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::str16, static_cast<std::uint16_t>(value.size()));
        } else if (value.size() < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::str32, static_cast<std::uint32_t>(value.size()));
        } else {
            throw std::length_error("String is too long to be serialized.");
        }

        auto const* src = reinterpret_cast<B const*>(value.data());
        if constexpr (requires { store_.write(src, value.size()); }) {
            store_.write(src, value.size());
        } else {
            std::copy(src, src + value.size(), store_);
        }
    }

    void pack_type(std::vector<B> const& value) {
        if (value.size() < std::numeric_limits<std::uint8_t>::max()) {
            emplace_constant(FormatConstants::bin8);
            *store_++ = static_cast<B>(value.size());
        } else if (value.size() < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::bin16, static_cast<std::uint16_t>(value.size()));
        } else if (value.size() < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::bin32, static_cast<std::uint32_t>(value.size()));
        } else {
            throw std::length_error("Vector is too long to be serialized.");
        }
        auto const* src = reinterpret_cast<B const*>(value.data());
        if constexpr (requires { store_.write(src, value.size()); }) {
            store_.write(src, value.size());
        } else {
            std::copy(src, src + value.size(), store_);
        }
    }

    template<std::size_t E>
    void pack_type(std::span<B const, E> const& value) {
        if (value.size() < std::numeric_limits<std::uint8_t>::max()) {
            emplace_constant(FormatConstants::bin8);
            *store_++ = static_cast<B>(value.size());
        } else if (value.size() < std::numeric_limits<std::uint16_t>::max()) {
            emplace_combined(FormatConstants::bin16, static_cast<std::uint16_t>(value.size()));
        } else if (value.size() < std::numeric_limits<std::uint32_t>::max()) {
            emplace_combined(FormatConstants::bin32, static_cast<std::uint32_t>(value.size()));
        } else {
            throw std::length_error("Span is too long to be serialized.");
        }
        auto const* src = reinterpret_cast<B const*>(value.data());
        if constexpr (requires { store_.write(src, value.size()); }) {
            store_.write(src, value.size());
        } else {
            std::copy(src, src + value.size(), store_);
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
    { t.pack(p) };
};

template<ByteType B, std::output_iterator<B> Iter, PackableObject<Packer<B, Iter>> T>
void pack(Iter iterator, T const& obj) {
    Packer<B, Iter> packer{iterator};
    return obj.pack(packer);
}

template<
    Container C, PackableObject<Packer<typename C::value_type, std::back_insert_iterator<C>>> T>
void pack(std::back_insert_iterator<C> iterator, T const& obj) {
    return pack<typename C::value_type, std::back_insert_iterator<C>, T>(iterator, obj);
}
}  // namespace msgpack23

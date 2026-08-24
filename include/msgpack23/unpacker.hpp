#pragma once

#include <chrono>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "concepts.hpp"
#include "constants.hpp"
#include "endian.hpp"

namespace msgpack23 {

template<ByteType B>
class Unpacker final {
   public:
    Unpacker() : data_() {}

    explicit Unpacker(std::span<B const> const data) : data_(data) {}

    template<typename... Types>
    void unpack(Types&... args) {
        (unpack_type(args), ...);
    }

    template<typename... Types>
    void unpack_as_array(Types&... args) {
        const auto size = unpack_array_header();
        if (size != sizeof...(Types)) {
            throw std::logic_error("Array size does not match number of arguments");
        }
        (unpack_type(args), ...);
    }

    [[nodiscard]] std::size_t read_array_header() { return unpack_array_header(); }

    template<typename T>
    [[nodiscard]] T read() {
        T value{};
        unpack_type(value);
        return value;
    }

   private:
    std::span<B const> data_;
    std::size_t position_{0};

    [[nodiscard]] std::byte current() const {
        if (position_ < data_.size()) {
            return static_cast<std::byte>(data_[position_]);
        }
        throw std::out_of_range("Unpacker doesn't have enough data.");
    }

    void increment(std::size_t const count = 1) {
        if (position_ + count > data_.size()) {
            throw std::out_of_range("Unpacker doesn't have enough data.");
        }
        position_ += count;
    }

    [[nodiscard]] bool check_constant(FormatConstants const& value) const {
        return current() == static_cast<std::byte>(std::to_underlying(value));
    }

    [[nodiscard]] FormatConstants current_constant() const {
        return static_cast<FormatConstants>(std::to_integer<std::uint8_t>(current()));
    }

    template<typename T, std::enable_if_t<std::is_unsigned_v<T>, int> = 0>
    [[nodiscard]] T read_integral() {
        if (position_ + sizeof(T) > data_.size()) {
            throw std::out_of_range("Unpacker doesn't have enough data.");
        }
        T result{};
        std::memcpy(&result, data_.data() + position_, sizeof(T));
        increment(sizeof(T));
        result = from_big_endian(result);
        return result;
    }

    template<FormatConstants FC, typename T, typename U>
    [[nodiscard]] bool read_conditional(U& out) {
        if (check_constant(FC)) {
            increment();
            out = static_cast<U>(read_integral<T>());
            return true;
        }
        return false;
    }

    template<typename Variant, std::size_t Index = 0>
    Variant create_variant_by_index(std::size_t const i) {
        if constexpr (Index < std::variant_size_v<Variant>) {
            if (i == Index) {
                return Variant{std::in_place_index<Index>};
            }
            return create_variant_by_index<Variant, Index + 1>(i);
        } else {
            throw std::logic_error("Invalid variant index");
        }
    }

    [[nodiscard]] std::size_t unpack_map_header() {
        std::size_t map_size = 0;
        if (read_conditional<FormatConstants::map32, std::uint32_t>(map_size) or
            read_conditional<FormatConstants::map16, std::uint16_t>(map_size)) {
        } else {
            map_size = std::to_integer<std::size_t>(current() & static_cast<std::byte>(0b00001111));
            increment();
        }
        return map_size;
    }

    [[nodiscard]] std::size_t unpack_array_header() {
        std::size_t array_size = 0;
        if (read_conditional<FormatConstants::array32, std::uint32_t>(array_size) or
            read_conditional<FormatConstants::array16, std::uint16_t>(array_size)) {
        } else {
            array_size =
                std::to_integer<std::size_t>(current() & static_cast<std::byte>(0b00001111));
            increment();
        }
        return array_size;
    }

    template<MapLike T>
        requires CollectionLike<T> and (!EnumLike<T>)
    void unpack_type(T& value) {
        using KeyType = typename T::key_type;
        using ValueType = typename T::mapped_type;
        auto const map_size = unpack_map_header();
        for (auto i = 0; i < map_size; ++i) {
            KeyType key{};
            ValueType val{};
            unpack_type(key);
            unpack_type(val);
            value.insert_or_assign(key, val);
        }
    }

    template<CollectionLike T>
        requires(!MapLike<T>) and EmplaceAvailable<T> and (!EnumLike<T>)
    void unpack_type(T& value) {
        using ValueType = typename T::value_type;
        auto const array_size = unpack_array_header();
        for (auto i = 0; i < array_size; ++i) {
            ValueType val{};
            unpack_type(val);
            value.emplace_back(val);
        }
    }

    template<CollectionLike T>
        requires(!MapLike<T>) and (!EmplaceAvailable<T>) and (!EnumLike<T>)
    void unpack_type(T& value) {
        using ValueType = typename T::value_type;
        std::vector<ValueType> vec;
        unpack_type(vec);
        std::copy(vec.begin(), vec.end(), value.begin());
    }

    template<EnumLike T>
    void unpack_type(T& value) {
        unpack_type(reinterpret_cast<std::underlying_type_t<T>&>(value));
    }

    template<typename T>
        requires VariantLike<T>
    void unpack_type(T& value) {
        std::size_t size = 0;
        switch (current_constant()) {
            case FormatConstants::fixext1:
                increment();
                size = 1;
                break;
            case FormatConstants::fixext2:
                increment();
                size = 2;
                break;
            case FormatConstants::fixext4:
                increment();
                size = 4;
                break;
            case FormatConstants::fixext8:
                increment();
                size = 8;
                break;
            case FormatConstants::fixext16:
                increment();
                size = 16;
                break;
            case FormatConstants::ext8:
                increment();
                size = read_integral<std::uint8_t>();
                break;
            case FormatConstants::ext16:
                increment();
                size = read_integral<std::uint16_t>();
                break;
            case FormatConstants::ext32:
                increment();
                size = read_integral<std::uint32_t>();
                break;
            default:
                throw std::logic_error("Unexpected format for std::variant");
        }
        auto const index = static_cast<std::int8_t>(read_integral<std::uint8_t>());

        if (index < 0 or index > static_cast<std::int8_t>(std::variant_size_v<T> - 1)) {
            throw std::out_of_range("Invalid variant index");
        }

        auto const data_start = data_.subspan(position_, size);
        increment(size);

        value = create_variant_by_index<T>(index);

        std::visit(
            [this, &data_start](auto& arg) {
                Unpacker unpacker(data_start);
                unpacker.unpack(arg);
            },
            value
        );
    }

    template<typename T>
        requires(!CollectionLike<T>) and (!MapLike<T>) and (!EnumLike<T>) and (!VariantLike<T>)
    void unpack_type(T& value) {
        value.unpack(*this);
    }

    template<typename Clock, typename Duration>
    void unpack_type(std::chrono::time_point<Clock, Duration>& value) {
        using duration_t = typename std::chrono::time_point<Clock, Duration>::duration;
        using time_point_t = std::chrono::time_point<Clock, Duration>;
        time_point_t tp{};
        switch (current_constant()) {
            case FormatConstants::fixext4: {
                increment();
                if (static_cast<std::int8_t>(current()) == -1) {
                    increment();
                    auto const seconds = read_integral<std::uint32_t>();
                    tp += std::chrono::seconds(seconds);
                    value = tp;
                    return;
                }
                break;
            }
            case FormatConstants::fixext8: {
                increment();
                if (static_cast<std::int8_t>(current()) == -1) {
                    increment();
                    constexpr auto seconds_mask = 0x00000003FFFFFFFFLL;
                    auto const data64 = read_integral<std::uint64_t>();
                    auto const nano_seconds = static_cast<std::uint32_t>(data64 >> 34);
                    auto const seconds = data64 & seconds_mask;
                    tp += std::chrono::duration_cast<duration_t>(
                        std::chrono::nanoseconds(nano_seconds)
                    );
                    tp += std::chrono::seconds(seconds);
                    value = tp;
                    return;
                }
                break;
            }
            case FormatConstants::ext8: {
                increment();
                [[maybe_unused]] auto const size = read_integral<std::uint8_t>();
                if (static_cast<std::int8_t>(current()) == -1) {
                    increment();
                    auto const nano_seconds = read_integral<std::uint32_t>();
                    auto const seconds = static_cast<std::int64_t>(read_integral<std::uint64_t>());
                    tp += std::chrono::duration_cast<duration_t>(
                        std::chrono::nanoseconds(nano_seconds)
                    );
                    tp += std::chrono::seconds(seconds);
                    value = tp;
                    return;
                }
                break;
            }
            default:
                break;
        }
        throw std::logic_error("Unexpected value");
    }

    template<typename... Elements>
    void unpack_type(std::tuple<Elements...>& value) {
        std::apply([this](auto&... elems) { (unpack_type(elems), ...); }, value);
    }

    void unpack_type(std::int8_t& value) {
        switch (current_constant()) {
            case FormatConstants::int8:
                increment();
            default:
                value = static_cast<std::int8_t>(current());
                increment();
        }
    }

    void unpack_type(std::int16_t& value) {
        switch (current_constant()) {
            case FormatConstants::int16: {
                increment();
                auto const tmp = read_integral<std::uint16_t>();
                value = static_cast<std::int16_t>(tmp);
                break;
            }
            case FormatConstants::int8: {
                std::int8_t val;
                unpack_type(val);
                value = static_cast<std::int16_t>(val);
                break;
            }
            default: {
                value = static_cast<std::int8_t>(current());
                increment();
                break;
            }
        }
    }

    void unpack_type(std::int32_t& value) {
        switch (current_constant()) {
            case FormatConstants::int32: {
                increment();
                auto const tmp = read_integral<std::uint32_t>();
                value = static_cast<std::int32_t>(tmp);
                break;
            }
            case FormatConstants::int16: {
                std::int16_t val;
                unpack_type(val);
                value = val;
                break;
            }
            case FormatConstants::int8: {
                std::int8_t val;
                unpack_type(val);
                value = static_cast<std::int32_t>(val);
                break;
            }
            default: {
                value = static_cast<std::int32_t>(current());
                increment();
                break;
            }
        }
    }

    void unpack_type(std::int64_t& value) {
        switch (current_constant()) {
            case FormatConstants::int64: {
                increment();
                auto const tmp = read_integral<std::uint64_t>();
                value = static_cast<std::int64_t>(tmp);
                break;
            }
            case FormatConstants::int32: {
                std::int32_t val;
                unpack_type(val);
                value = val;
                break;
            }
            case FormatConstants::int16: {
                std::int16_t val;
                unpack_type(val);
                value = val;
                break;
            }
            case FormatConstants::int8: {
                std::int8_t val;
                unpack_type(val);
                value = static_cast<std::int64_t>(val);
                break;
            }
            default: {
                value = static_cast<std::int64_t>(current());
                increment();
            }
        }
    }

    void unpack_type(std::uint8_t& value) {
        switch (current_constant()) {
            case FormatConstants::uint8: {
                increment();
            }
            default: {
                value = std::to_integer<std::uint8_t>(current());
                increment();
                break;
            }
        }
    }

    void unpack_type(std::uint16_t& value) {
        switch (current_constant()) {
            case FormatConstants::uint16: {
                increment();
                value = read_integral<std::uint16_t>();
                break;
            }
            case FormatConstants::uint8: {
                increment();
            }
            default: {
                value = std::to_integer<std::uint16_t>(current());
                increment();
                break;
            }
        }
    }

    void unpack_type(std::uint32_t& value) {
        switch (current_constant()) {
            case FormatConstants::uint32: {
                increment();
                value = read_integral<std::uint32_t>();
                break;
            }
            case FormatConstants::uint16: {
                increment();
                value = read_integral<std::uint16_t>();
                break;
            }
            case FormatConstants::uint8: {
                increment();
            }
            default: {
                value = std::to_integer<std::uint32_t>(current());
                increment();
                break;
            }
        }
    }

    void unpack_type(std::uint64_t& value) {
        switch (current_constant()) {
            case FormatConstants::uint64: {
                increment();
                value = read_integral<std::uint64_t>();
                break;
            }
            case FormatConstants::uint32: {
                increment();
                value = read_integral<std::uint32_t>();
                break;
            }
            case FormatConstants::uint16: {
                increment();
                value = read_integral<std::uint16_t>();
                break;
            }
            case FormatConstants::uint8: {
                increment();
            }
            default: {
                value = std::to_integer<std::uint64_t>(current());
                increment();
            }
        }
    }

    void unpack_type(std::nullptr_t&) {
        switch (current_constant()) {
            case FormatConstants::nil:
                increment();
                break;
            default:
                throw std::logic_error("Unexpected value");
        }
    }

    void unpack_type(bool& value) {
        switch (current_constant()) {
            case FormatConstants::false_bool:
            case FormatConstants::true_bool:
                value = not check_constant(FormatConstants::false_bool);
                increment();
                break;
            default:
                throw std::logic_error("Unexpected value");
        }
    }

    void unpack_type(float& value) {
        switch (current_constant()) {
            case FormatConstants::float32: {
                increment();
                auto const data = read_integral<std::uint32_t>();
                value = std::bit_cast<float>(data);
                break;
            }
            default: {
                throw std::logic_error("Unexpected value");
            }
        }
    }

    void unpack_type(double& value) {
        switch (current_constant()) {
            case FormatConstants::float64: {
                increment();
                auto const data = read_integral<std::uint64_t>();
                value = std::bit_cast<double>(data);
                break;
            }
            default: {
                throw std::logic_error("Unexpected value");
            }
        }
    }

    void unpack_type(std::string& value) {
        std::size_t str_size = 0;
        if (read_conditional<FormatConstants::str32, std::uint32_t>(str_size) or
            read_conditional<FormatConstants::str16, std::uint16_t>(str_size) or
            read_conditional<FormatConstants::str8, std::uint8_t>(str_size)) {
        } else {
            str_size = std::to_integer<std::size_t>(current() & static_cast<std::byte>(0b00011111));
            increment();
        }
        if (position_ + str_size > data_.size()) {
            throw std::out_of_range("String position is out of range");
        }
        value = std::string(reinterpret_cast<const char*>(data_.data() + position_), str_size);
        increment(str_size);
    }

    void unpack_type(std::vector<B>& value) {
        std::size_t bin_size = 0;
        if (read_conditional<FormatConstants::bin32, std::uint32_t>(bin_size) or
            read_conditional<FormatConstants::bin16, std::uint16_t>(bin_size) or
            read_conditional<FormatConstants::bin8, std::uint8_t>(bin_size)) {
        } else {
            throw std::logic_error("Unexpected value");
        }
        if (position_ + bin_size > data_.size()) {
            throw std::out_of_range("Vector position is out of range");
        }
        auto const* src = data_.data() + position_;
        value.assign(src, src + bin_size);
        increment(bin_size);
    }

    // Zero-copy alternative to the vector overload: returns a view into the
    // internal buffer instead of copying. Valid only for the Unpacker's
    // lifetime.
    template<std::size_t E>
    void unpack_type(std::span<B const, E>& value) {
        std::size_t bin_size = 0;
        if (read_conditional<FormatConstants::bin32, std::uint32_t>(bin_size) or
            read_conditional<FormatConstants::bin16, std::uint16_t>(bin_size) or
            read_conditional<FormatConstants::bin8, std::uint8_t>(bin_size)) {
        } else {
            throw std::logic_error("Unexpected value");
        }
        if (position_ + bin_size > data_.size()) {
            throw std::out_of_range("Span position is out of range");
        }
        value = data_.subspan(position_, bin_size);
        increment(bin_size);
    }
};

template<typename T>
Unpacker(std::span<T const>) -> Unpacker<std::remove_const_t<T>>;

template<Container C>
Unpacker(C const&) -> Unpacker<typename C::value_type>;

template<typename T, typename U>
concept UnpackableObject = requires(T t, U u) { t.unpack(u); };

template<typename T, ByteType B>
    requires UnpackableObject<T, Unpacker<B>>
[[nodiscard]] T unpack(std::span<B const> const data) {
    Unpacker unpacker(data);
    T obj{};
    obj.unpack(unpacker);
    return obj;
}

template<typename T, SpanConvertible C>
    requires UnpackableObject<T, Unpacker<std::remove_const_t<std::ranges::range_value_t<C>>>>
[[nodiscard]] T unpack(C const& data) {
    using B = std::remove_const_t<std::ranges::range_value_t<C>>;
    return unpack<T>(std::span<B const>{data});
}
}  // namespace msgpack23

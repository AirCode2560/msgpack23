#pragma once

#include <chrono>
#include <cstddef>
#include <cstring>
#include <expected>
#include <limits>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "concepts.hpp"
#include "constants.hpp"
#include "endian.hpp"
#include "unpack_error.hpp"

namespace msgpack23 {

template<ByteType B>
class Unpacker final {
   public:
    Unpacker() : data_() {}

    explicit Unpacker(std::span<B const> const data) : data_(data) {}

    template<typename T, typename... Ts>
    UnpackResult<void> unpack(T& first, Ts&... rest) {
        return unpack_type(first).and_then([&] {
            if constexpr (sizeof...(rest) > 0) {
                return unpack(rest...);
            } else {
                return UnpackResult<void>{};
            }
        });
    }

    template<typename... Ts>
    UnpackResult<void> unpack_as_array(Ts&... args) {
        return unpack_array_header().and_then([&](std::size_t array_size) {
            if (array_size != sizeof...(Ts)) {
                return UnpackResult<void>{std::unexpected(UnpackError::invalid_array_size)};
            }
            if constexpr (sizeof...(Ts) == 0) {
                return UnpackResult<void>{};
            } else {
                return unpack(args...);
            }
        });
    }

    [[nodiscard]] UnpackResult<std::size_t> read_array_header() { return unpack_array_header(); }

    [[nodiscard]] UnpackResult<std::size_t> read_map_header() { return unpack_map_header(); }

    template<typename T>
    [[nodiscard]] UnpackResult<T> read() {
        T value{};
        return unpack_type(value).transform([&] { return value; });
    }

   private:
    std::span<B const> data_;
    std::size_t position_{0};

    [[nodiscard]] UnpackResult<std::byte> current() const {
        if (position_ < data_.size()) {
            return static_cast<std::byte>(data_[position_]);
        }
        return std::unexpected(UnpackError::insufficient_data);
    }

    UnpackResult<void> increment(std::size_t const count = 1) {
        if (position_ + count > data_.size()) {
            return std::unexpected(UnpackError::insufficient_data);
        }
        position_ += count;
        return {};
    }

    [[nodiscard]] UnpackResult<bool> check_constant(FormatConstants const& value) const {
        return current().transform([value](std::byte current) {
            return current == static_cast<std::byte>(std::to_underlying(value));
        });
    }

    [[nodiscard]] UnpackResult<FormatConstants> current_constant() const {
        return current().transform([](std::byte current) {
            return static_cast<FormatConstants>(std::to_integer<std::uint8_t>(current));
        });
    }

    template<typename T, std::enable_if_t<std::is_unsigned_v<T>, int> = 0>
    [[nodiscard]] UnpackResult<T> read_integral() {
        if (position_ + sizeof(T) > data_.size()) {
            return std::unexpected(UnpackError::insufficient_data);
        }

        T result{};
        std::memcpy(&result, data_.data() + position_, sizeof(T));
        position_ += sizeof(T);

        result = from_big_endian(result);
        return result;
    }

    template<FormatConstants FC, typename T, typename U>
    [[nodiscard]] UnpackResult<bool> read_conditional(U& out) {
        return check_constant(FC).and_then([&](bool matches) {
            if (!matches) {
                return std::expected<bool, UnpackError>{false};
            }

            return increment().and_then([&] { return read_integral<T>(); }).transform([&](T value) {
                out = static_cast<U>(value);
                return true;
            });
        });
    }

    template<typename Variant, std::size_t Index = 0>
    UnpackResult<Variant> create_variant_by_index(std::size_t const i) {
        if constexpr (Index < std::variant_size_v<Variant>) {
            if (i == Index) {
                return Variant{std::in_place_index<Index>};
            }
            return create_variant_by_index<Variant, Index + 1>(i);
        } else {
            return std::unexpected(UnpackError::invalid_variant_index);
        }
    }

    [[nodiscard]] UnpackResult<std::size_t> unpack_map_header() {
        std::size_t map_size = 0;

        auto result_u32 = read_conditional<FormatConstants::map32, std::uint32_t>(map_size);
        if (!result_u32) {
            return std::unexpected(result_u32.error());
        }
        if (*result_u32) {
            return map_size;
        }

        auto result_u16 = read_conditional<FormatConstants::map16, std::uint16_t>(map_size);
        if (!result_u16) {
            return std::unexpected(result_u16.error());
        }
        if (*result_u16) {
            return map_size;
        }

        auto current_value = current();
        if (!current_value) {
            return std::unexpected(current_value.error());
        }

        map_size =
            std::to_integer<std::size_t>(*current_value & static_cast<std::byte>(0b00001111));

        return increment().transform([map_size] { return map_size; });
    }

    [[nodiscard]] UnpackResult<std::size_t> unpack_array_header() {
        std::size_t array_size = 0;

        auto result_u32 = read_conditional<FormatConstants::array32, std::uint32_t>(array_size);
        if (!result_u32) {
            return std::unexpected(result_u32.error());
        }
        if (*result_u32) {
            return array_size;
        }

        auto result_u16 = read_conditional<FormatConstants::array16, std::uint16_t>(array_size);
        if (!result_u16) {
            return std::unexpected(result_u16.error());
        }
        if (*result_u16) {
            return array_size;
        }

        auto current_value = current();
        if (!current_value) {
            return std::unexpected(current_value.error());
        }

        array_size =
            std::to_integer<std::size_t>(*current_value & static_cast<std::byte>(0b00001111));

        return increment().transform([array_size] { return array_size; });
    }

    [[nodiscard]] UnpackResult<std::size_t> unpack_string_header() {
        std::size_t str_size = 0;

        auto result_s32 = read_conditional<FormatConstants::str32, std::uint32_t>(str_size);
        if (!result_s32) {
            return std::unexpected(result_s32.error());
        }
        if (*result_s32) {
            return str_size;
        }

        auto result_s16 = read_conditional<FormatConstants::str16, std::uint16_t>(str_size);
        if (!result_s16) {
            return std::unexpected(result_s16.error());
        }
        if (*result_s16) {
            return str_size;
        }

        auto result_s8 = read_conditional<FormatConstants::str8, std::uint8_t>(str_size);
        if (!result_s8) {
            return std::unexpected(result_s8.error());
        }
        if (*result_s8) {
            return str_size;
        }

        auto current_value = current();
        if (!current_value) {
            return std::unexpected(current_value.error());
        }

        str_size =
            std::to_integer<std::size_t>(*current_value & static_cast<std::byte>(0b00011111));

        return increment().transform([str_size] { return str_size; });
    }

    [[nodiscard]] UnpackResult<std::size_t> unpack_binary_header() {
        std::size_t bin_size = 0;

        auto result_u32 = read_conditional<FormatConstants::bin32, std::uint32_t>(bin_size);
        if (!result_u32) {
            return std::unexpected(result_u32.error());
        }
        if (*result_u32) {
            return bin_size;
        }

        auto result_u16 = read_conditional<FormatConstants::bin16, std::uint16_t>(bin_size);
        if (!result_u16) {
            return std::unexpected(result_u16.error());
        }
        if (*result_u16) {
            return bin_size;
        }

        auto result_u8 = read_conditional<FormatConstants::bin8, std::uint8_t>(bin_size);
        if (!result_u8) {
            return std::unexpected(result_u8.error());
        }
        if (*result_u8) {
            return bin_size;
        }

        return std::unexpected(UnpackError::unexpected_value);
    }

    [[nodiscard]] UnpackResult<std::size_t> unpack_extension_header() {
        UnpackResult<std::size_t> size = 0;

        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::fixext1:
                size = increment().transform([] { return std::size_t{1}; });
                break;
            case FormatConstants::fixext2:
                size = increment().transform([] { return std::size_t{2}; });
                break;
            case FormatConstants::fixext4:
                size = increment().transform([] { return std::size_t{4}; });
                break;
            case FormatConstants::fixext8:
                size = increment().transform([] { return std::size_t{8}; });
                break;
            case FormatConstants::fixext16:
                size = increment().transform([] { return std::size_t{16}; });
                break;
            case FormatConstants::ext8:
                size = increment().and_then(
                                      [this] { return read_integral<std::uint8_t>(); }
                ).transform([](std::uint8_t value) { return static_cast<std::size_t>(value); });
                break;
            case FormatConstants::ext16:
                size = increment().and_then(
                                      [this] { return read_integral<std::uint16_t>(); }
                ).transform([](std::uint16_t value) { return static_cast<std::size_t>(value); });
                break;
            case FormatConstants::ext32:
                size = increment().and_then(
                                      [this] { return read_integral<std::uint32_t>(); }
                ).transform([](std::uint32_t value) { return static_cast<std::size_t>(value); });
                break;
            default:
                return std::unexpected(UnpackError::unexpected_format);
        }

        return size;
    }

    template<MapLike T>
        requires CollectionLike<T> && (!EnumLike<T>)
    UnpackResult<void> unpack_type(T& value) {
        using KeyType = typename T::key_type;
        using ValueType = typename T::mapped_type;

        return unpack_map_header().and_then([&](std::size_t map_size) {
            for (auto i = 0; i < map_size; ++i) {
                KeyType key{};
                ValueType val;

                auto result = unpack(key, val);

                if (!result) {
                    return result;
                }

                value.insert_or_assign(key, val);
            }
            return UnpackResult<void>{};
        });
    }

    template<CollectionLike T>
        requires(!MapLike<T>) && EmplaceAvailable<T> && (!EnumLike<T>)
    UnpackResult<void> unpack_type(T& value) {
        using ValueType = typename T::value_type;

        return unpack_array_header().and_then([&](std::size_t array_size) {
            for (auto i = 0; i < array_size; ++i) {
                ValueType val{};

                auto result = unpack_type(val);

                if (!result) {
                    return result;
                }

                value.emplace_back(val);
            }
            return UnpackResult<void>{};
        });
    }

    template<CollectionLike T>
        requires(!MapLike<T>) && (!EmplaceAvailable<T>) && (!EnumLike<T>)
    UnpackResult<void> unpack_type(T& value) {
        using ValueType = typename T::value_type;

        std::vector<ValueType> vec;

        auto result = unpack_type(vec);

        if (!result) {
            return result;
        }

        std::copy(vec.begin(), vec.end(), value.begin());

        return {};
    }

    template<EnumLike T>
    UnpackResult<void> unpack_type(T& value) {
        return unpack_type(reinterpret_cast<std::underlying_type_t<T>&>(value));
    }

    template<typename T>
        requires VariantLike<T>
    UnpackResult<void> unpack_type(T& value) {
        return unpack_extension_header().and_then([&](std::size_t size) {
            return read_integral<std::uint8_t>().and_then([&](std::uint8_t raw_index) {
                auto const index = static_cast<std::int8_t>(raw_index);
                if (index < 0 || index >= static_cast<std::int8_t>(std::variant_size_v<T>)) {
                    return UnpackResult<void>{std::unexpected(UnpackError::invalid_variant_index)};
                }
                if (position_ + size > data_.size()) {
                    return UnpackResult<void>{std::unexpected(UnpackError::insufficient_data)};
                }
                auto const data_start = data_.subspan(position_, size);

                return increment(size).and_then(
                                          [&] { return create_variant_by_index<T>(index); }
                ).and_then([&](T variant) {
                    value = std::move(variant);
                    return std::visit(
                        [data_start](auto& arg) -> UnpackResult<void> {
                            Unpacker unpacker(data_start);
                            return unpacker.unpack_type(arg);
                        },
                        value
                    );
                });
            });
        });
    }

    template<typename T>
        requires(!std::integral<T>) && (!CollectionLike<T>) && (!MapLike<T>) && (!EnumLike<T>) &&
        (!VariantLike<T>)
    UnpackResult<void> unpack_type(T& value) {
        return value.unpack(*this);
    }

    template<typename Clock, typename Duration>
    UnpackResult<void> unpack_type(std::chrono::time_point<Clock, Duration>& value) {
        using TimePoint = std::chrono::time_point<Clock, Duration>;
        TimePoint tp{};

        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::fixext4: {
                return increment()
                    .and_then([this] { return current(); })
                    .and_then([this](std::byte type) {
                        if (static_cast<std::int8_t>(type) != -1) {
                            return UnpackResult<void>{
                                std::unexpected(UnpackError::unexpected_format)
                            };
                        }
                        return increment();
                    })
                    .and_then([this] { return read_integral<std::uint32_t>(); })
                    .transform([&](std::uint32_t seconds) {
                        tp += std::chrono::seconds(seconds);
                        value = tp;
                    });
            }
            case FormatConstants::fixext8: {
                return increment()
                    .and_then([this] { return current(); })
                    .and_then([this](std::byte type) {
                        if (static_cast<std::int8_t>(type) != -1) {
                            return UnpackResult<void>{
                                std::unexpected(UnpackError::unexpected_format)
                            };
                        }
                        return increment();
                    })
                    .and_then([this] { return read_integral<std::uint64_t>(); })
                    .transform([&](std::uint64_t data64) {
                        constexpr auto seconds_mask = 0x00000003FFFFFFFFLL;
                        auto const nano_seconds = static_cast<std::uint32_t>(data64 >> 34);
                        auto const seconds = data64 & seconds_mask;
                        tp += std::chrono::duration_cast<Duration>(
                            std::chrono::nanoseconds(nano_seconds)
                        );
                        tp += std::chrono::seconds(static_cast<std::int64_t>(seconds));
                        value = tp;
                    });
            }
            case FormatConstants::ext8: {
                return increment()
                    .and_then([this] { return read_integral<std::uint8_t>(); })
                    .and_then([this](std::uint8_t size) -> UnpackResult<void> {
                        if (size != 12) {
                            return std::unexpected(UnpackError::unexpected_format);
                        }
                        return current().and_then([this](std::byte type) -> UnpackResult<void> {
                            if (static_cast<std::int8_t>(type) != -1) {
                                return std::unexpected(UnpackError::unexpected_format);
                            }
                            return increment();
                        });
                    })
                    .and_then([this] { return read_integral<std::uint32_t>(); })
                    .and_then([&](std::uint32_t nano_seconds) {
                        return read_integral<std::uint64_t>().transform([&](std::uint64_t seconds) {
                            tp += std::chrono::duration_cast<Duration>(
                                std::chrono::nanoseconds(nano_seconds)
                            );
                            tp += std::chrono::seconds(static_cast<std::int64_t>(seconds));
                            value = tp;
                        });
                    });
            }
            default:
                return std::unexpected(UnpackError::unexpected_value);
        }
    }

    template<typename... Elements>
    UnpackResult<void> unpack_type(std::tuple<Elements...>& value) {
        return std::apply([this](auto&... elems) { return unpack(elems...); }, value);
    }

    UnpackResult<void> unpack_type(std::int8_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::int8:
                return increment().and_then(
                                      [&] { return read_integral<std::uint8_t>(); }
                ).transform([&](std::uint8_t val) { value = static_cast<std::int8_t>(val); });
            default:
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::int8_t>(b);
                    return increment();
                });
        }
    }

    UnpackResult<void> unpack_type(std::int16_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::int16: {
                return increment().and_then(
                                      [&] { return read_integral<std::uint16_t>(); }
                ).transform([&](std::uint16_t val) { value = static_cast<std::int16_t>(val); });
            }
            case FormatConstants::int8: {
                std::int8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int16_t>(val); });
            }
            default: {
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::int16_t>(b);
                    return increment();
                });
            }
        }
    }

    UnpackResult<void> unpack_type(std::int32_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::int32: {
                return increment().and_then(
                                      [&] { return read_integral<std::uint32_t>(); }
                ).transform([&](std::uint32_t val) { value = static_cast<std::int32_t>(val); });
            }
            case FormatConstants::int16: {
                std::int16_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int32_t>(val); });
            }
            case FormatConstants::int8: {
                std::int8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int32_t>(val); });
            }
            default: {
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::int32_t>(b);
                    return increment();
                });
            }
        }
    }

    UnpackResult<void> unpack_type(std::int64_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::int64: {
                return increment().and_then(
                                      [&] { return read_integral<std::uint64_t>(); }
                ).transform([&](std::uint64_t val) { value = static_cast<std::int64_t>(val); });
            }
            case FormatConstants::int32: {
                std::int32_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int64_t>(val); });
            }
            case FormatConstants::int16: {
                std::int16_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int64_t>(val); });
            }
            case FormatConstants::int8: {
                std::int8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::int64_t>(val); });
            }
            default: {
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::int64_t>(b);
                    return increment();
                });
            }
        }
    }

    UnpackResult<void> unpack_type(std::uint8_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::uint8:
                return increment().and_then(
                                      [this] { return read_integral<std::uint8_t>(); }
                ).transform([&](std::uint8_t val) { value = val; });
            default:
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::uint8_t>(b);
                    return increment();
                });
        }
    }

    UnpackResult<void> unpack_type(std::uint16_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::uint16:
                return increment().and_then(
                                      [this] { return read_integral<std::uint16_t>(); }
                ).transform([&](std::uint16_t val) { value = val; });
            case FormatConstants::uint8: {
                std::uint8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint16_t>(val); });
            }
            default:
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::uint16_t>(b);
                    return increment();
                });
        }
    }

    UnpackResult<void> unpack_type(std::uint32_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::uint32:
                return increment().and_then(
                                      [this] { return read_integral<std::uint32_t>(); }
                ).transform([&](std::uint32_t val) { value = val; });
            case FormatConstants::uint16: {
                std::uint16_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint32_t>(val); });
            }
            case FormatConstants::uint8: {
                std::uint8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint32_t>(val); });
            }
            default:
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::uint32_t>(b);
                    return increment();
                });
        }
    }

    UnpackResult<void> unpack_type(std::uint64_t& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }

        switch (*constant) {
            case FormatConstants::uint64:
                return increment().and_then(
                                      [this] { return read_integral<std::uint64_t>(); }
                ).transform([&](std::uint64_t val) { value = val; });
            case FormatConstants::uint32: {
                std::uint32_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint64_t>(val); });
            }
            case FormatConstants::uint16: {
                std::uint16_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint64_t>(val); });
            }
            case FormatConstants::uint8: {
                std::uint8_t val;
                return unpack_type(val).transform([&] { value = static_cast<std::uint64_t>(val); });
            }
            default:
                return current().and_then([&](std::byte b) {
                    value = std::to_integer<std::uint64_t>(b);
                    return increment();
                });
        }
    }

    UnpackResult<void> unpack_type(std::nullptr_t&) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }
        switch (*constant) {
            case FormatConstants::nil:
                return increment();
            default:
                return std::unexpected(UnpackError::unexpected_value);
        }
    }

    UnpackResult<void> unpack_type(bool& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }
        switch (*constant) {
            case FormatConstants::false_bool:
                value = false;
                return increment();
            case FormatConstants::true_bool:
                value = true;
                return increment();
            default:
                return std::unexpected(UnpackError::unexpected_value);
        }
    }

    UnpackResult<void> unpack_type(float& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }
        switch (*constant) {
            case FormatConstants::float32: {
                return increment().and_then(
                                      [this] { return read_integral<std::uint32_t>(); }
                ).transform([&](std::uint32_t data) { value = std::bit_cast<float>(data); });
            }
            default: {
                return std::unexpected(UnpackError::unexpected_value);
            }
        }
    }

    UnpackResult<void> unpack_type(double& value) {
        auto constant = current_constant();
        if (!constant) {
            return std::unexpected(constant.error());
        }
        switch (*constant) {
            case FormatConstants::float64: {
                return increment().and_then(
                                      [this] { return read_integral<std::uint64_t>(); }
                ).transform([&](std::uint64_t data) { value = std::bit_cast<double>(data); });
            }
            default: {
                return std::unexpected(UnpackError::unexpected_value);
            }
        }
    }

    UnpackResult<void> unpack_type(std::string& value) {
        return unpack_string_header().and_then([&](std::size_t str_size) {
            if (position_ + str_size > data_.size()) {
                return UnpackResult<void>{std::unexpected(UnpackError::insufficient_data)};
            }
            value = std::string(reinterpret_cast<const char*>(data_.data() + position_), str_size);
            return increment(str_size);
        });
    }

    UnpackResult<void> unpack_type(std::vector<B>& value) {
        return unpack_binary_header().and_then([&](std::size_t bin_size) {
            if (position_ + bin_size > data_.size()) {
                return UnpackResult<void>{std::unexpected(UnpackError::insufficient_data)};
            }
            auto const* src = data_.data() + position_;
            value.assign(src, src + bin_size);
            return increment(bin_size);
        });
    }

    // Zero-copy alternative to the vector overload: returns a view into the
    // internal buffer instead of copying. Valid only for the Unpacker's
    // lifetime.
    template<std::size_t E>
    UnpackResult<void> unpack_type(std::span<B const, E>& value) {
        return unpack_binary_header().and_then([&](std::size_t bin_size) {
            if (position_ + bin_size > data_.size()) {
                return UnpackResult<void>{std::unexpected(UnpackError::insufficient_data)};
            }
            value = data_.subspan(position_, bin_size);
            return increment(bin_size);
        });
    }

    template<std::integral T>
        requires(!std::same_as<T, bool>) && (!std::same_as<T, std::int8_t>) &&
        (!std::same_as<T, std::int16_t>) && (!std::same_as<T, std::int32_t>) &&
        (!std::same_as<T, std::int64_t>) && (!std::same_as<T, std::uint8_t>) &&
        (!std::same_as<T, std::uint16_t>) && (!std::same_as<T, std::uint32_t>) &&
        (!std::same_as<T, std::uint64_t>)
    UnpackResult<void> unpack_type(T& value) {
        if constexpr (std::signed_integral<T>) {
            std::int64_t tmp{};
            return unpack_type(tmp).and_then([&] {
                if (tmp < std::numeric_limits<T>::min() || tmp > std::numeric_limits<T>::max()) {
                    return UnpackResult<void>{std::unexpected(UnpackError::integer_out_of_range)};
                }
                value = static_cast<T>(tmp);
                return UnpackResult<void>{};
            });
        } else {
            std::uint64_t tmp{};
            return unpack_type(tmp).and_then([&] {
                if (tmp > std::numeric_limits<T>::max()) {
                    return UnpackResult<void>{std::unexpected(UnpackError::integer_out_of_range)};
                }
                value = static_cast<T>(tmp);
                return UnpackResult<void>{};
            });
        }
    }
};

template<typename T>
Unpacker(std::span<T const>) -> Unpacker<std::remove_const_t<T>>;

template<Container C>
Unpacker(C const&) -> Unpacker<typename C::value_type>;

template<typename T, typename U>
concept UnpackableObject = requires(T t, U u) {
    { t.unpack(u) } -> std::same_as<UnpackResult<void>>;
};

template<typename T, ByteType B>
    requires UnpackableObject<T, Unpacker<B>>
[[nodiscard]] UnpackResult<T> unpack(std::span<B const> const data) {
    Unpacker unpacker(data);
    T obj{};
    return obj.unpack(unpacker).transform([&] { return obj; });
}

template<typename T, SpanConvertible C>
    requires UnpackableObject<T, Unpacker<std::remove_const_t<std::ranges::range_value_t<C>>>>
[[nodiscard]] UnpackResult<T> unpack(C const& data) {
    using B = std::remove_const_t<std::ranges::range_value_t<C>>;
    return unpack<T>(std::span<B const>{data});
}
}  // namespace msgpack23

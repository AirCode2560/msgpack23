#pragma once

#include <format>
#include <string_view>

#include "pack_error.hpp"
#include "unpack_error.hpp"

template<>
struct std::formatter<msgpack23::PackError> : std::formatter<std::string_view> {
    auto format(msgpack23::PackError error, std::format_context& ctx) const {
        std::string_view message;

        switch (error) {
            case msgpack23::PackError::size_out_of_range:
                message = "size out of range";
                break;
            case msgpack23::PackError::invalid_variant_index:
                message = "invalid variant index";
                break;
        }

        return std::formatter<std::string_view>::format(message, ctx);
    }
};

template<>
struct std::formatter<msgpack23::UnpackError> : std::formatter<std::string_view> {
    auto format(msgpack23::UnpackError error, std::format_context& ctx) const {
        std::string_view message;

        switch (error) {
            case msgpack23::UnpackError::invalid_array_size:
                message = "invalid array size";
                break;
            case msgpack23::UnpackError::insufficient_data:
                message = "insufficient data";
                break;
            case msgpack23::UnpackError::invalid_variant_index:
                message = "invalid variant index";
                break;
            case msgpack23::UnpackError::unexpected_format:
                message = "unexpected format";
                break;
            case msgpack23::UnpackError::unexpected_value:
                message = "unexpected value";
                break;
            case msgpack23::UnpackError::position_out_of_range:
                message = "position out of range";
                break;
            case msgpack23::UnpackError::integer_out_of_range:
                message = "integer out of range";
                break;
        }

        return std::formatter<std::string_view>::format(message, ctx);
    }
};

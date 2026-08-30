#pragma once

#include <expected>

namespace msgpack23 {

enum class UnpackError {
    invalid_array_size,
    insufficient_data,
    invalid_variant_index,
    unexpected_format,
    unexpected_value,
    position_out_of_range,
    integer_out_of_range,
};

template<typename T>
using UnpackResult = std::expected<T, UnpackError>;
}  // namespace msgpack23

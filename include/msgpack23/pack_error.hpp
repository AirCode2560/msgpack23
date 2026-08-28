#pragma once

#include <expected>

namespace msgpack23 {

enum class PackError {
    size_out_of_range,
    invalid_variant_index,
};

template<typename T>
using PackResult = std::expected<T, PackError>;
}  // namespace msgpack23

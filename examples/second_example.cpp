//
// Created by Rene Windegger on 28/10/2025.
//
#include <cstdint>
#include <iterator>
#include <print>
#include <string>
#include <vector>

#include "msgpack23/error_formatters.hpp"
#include "msgpack23/msgpack23.hpp"

struct MyData {
    std::int64_t my_integer;
    std::string my_string;

    template<typename P>
    msgpack23::PackResult<void> pack(P& packer) const {
        return packer.pack(my_integer, my_string);
    }

    template<typename U>
    msgpack23::UnpackResult<void> unpack(U& unpacker) {
        return unpacker.unpack(my_integer, my_string);
    }
};

int main() {
    MyData const original{42, "Hello"};

    std::vector<unsigned char> data{};

    if (auto result = msgpack23::pack(std::back_inserter(data), original); !result) {
        std::println("Packing failed: {}", result.error());
        return 1;
    }

    auto result = msgpack23::unpack<MyData>(data);

    if (!result) {
        std::println("Unpacking failed: {}", result.error());
        return 1;
    }

    auto const& unpacked = *result;

    std::println("{} {}", unpacked.my_integer, unpacked.my_string);
}

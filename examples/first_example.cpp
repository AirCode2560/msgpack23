//
// Created by Rene Windegger on 28/10/2025.
//
#include <iostream>
#include <iterator>
#include <map>
#include <print>
#include <utility>
#include <vector>

#include "msgpack23/error_formatters.hpp"
#include "msgpack23/msgpack23.hpp"

int main() {
    std::map<std::string, int> const original{{"apple", 1}, {"banana", 2}};

    std::vector<unsigned char> data{};
    msgpack23::Packer packer{std::back_inserter(data)};
    if (auto pack_result = packer.pack(original); !pack_result) {
        std::println("Packing failed: {}", pack_result.error());
    }

    std::map<std::string, int> unpacked;
    msgpack23::Unpacker unpacker{data};
    if (auto unpack_result = unpacker.unpack(unpacked); !unpack_result) {
        std::println("Unpacking failed: {}", unpack_result.error());
    }

    for (auto const& [key, value] : unpacked) {
        std::println("{}: {}", key, value);
    }
}

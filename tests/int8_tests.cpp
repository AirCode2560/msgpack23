//
// Created by Rene Windegger on 14/02/2025.
//

#include <gtest/gtest.h>
#include <cstddef>
#include <msgpack23/msgpack23.hpp>

namespace {
class msgpack23_int8 : public testing::TestWithParam<std::int8_t> {};

struct Int8Struct {
    std::int8_t int8;

    template<class T>
    msgpack23::PackResult<void> pack(T& packer) const {
        return packer.pack(int8);
    }

    template<class T>
    msgpack23::UnpackResult<void> unpack(T& unpacker) {
        return unpacker.unpack(int8);
    }
};

TEST_P(msgpack23_int8, int8Test) {
    Int8Struct const testIntStruct{GetParam()};
    std::vector<std::byte> data{};
    auto const inserter = std::back_insert_iterator(data);

    ASSERT_TRUE(msgpack23::pack(inserter, testIntStruct));

    auto result = msgpack23::unpack<Int8Struct>(data);
    ASSERT_TRUE(result);

    auto [actual] = *result;
    EXPECT_EQ(actual, GetParam());
}

constexpr std::int8_t int8_numbers[] = {
    0,  1,  std::numeric_limits<std::int8_t>::min(), std::numeric_limits<std::int8_t>::max(),
    42, -42
};
INSTANTIATE_TEST_SUITE_P(SomeValuesTest, msgpack23_int8, testing::ValuesIn(int8_numbers));

TEST(msgpack23, int8Packing) {
    for (std::int8_t i = -10; i < 10; ++i) {
        std::vector<std::byte> data{};
        auto const inserter = std::back_insert_iterator(data);
        msgpack23::Packer packer{inserter};

        auto const expected =
            static_cast<std::int8_t>(i * (std::numeric_limits<std::int8_t>::max() / 10));

        ASSERT_TRUE(packer.pack(expected));

        msgpack23::Unpacker unpacker{data};
        std::int8_t actual{};

        ASSERT_TRUE(unpacker.unpack(actual));

        EXPECT_EQ(actual, expected);
    }
}
}  // namespace

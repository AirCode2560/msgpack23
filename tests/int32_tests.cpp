//
// Created by Rene Windegger on 14/02/2025.
//

#include <gtest/gtest.h>
#include <cstddef>
#include <msgpack23/msgpack23.hpp>

namespace {
class msgpack23_int32 : public testing::TestWithParam<std::int32_t> {};

struct Int32Struct {
    std::int32_t int32;

    template<class T>
    msgpack23::PackResult<void> pack(T& packer) const {
        return packer.pack(int32);
    }

    template<class T>
    msgpack23::UnpackResult<void> unpack(T& unpacker) {
        return unpacker.unpack(int32);
    }
};

TEST_P(msgpack23_int32, intTest) {
    Int32Struct const testIntStruct{GetParam()};
    std::vector<std::byte> data{};
    auto const inserter = std::back_insert_iterator(data);

    ASSERT_TRUE(msgpack23::pack(inserter, testIntStruct));

    auto result = msgpack23::unpack<Int32Struct>(data);
    ASSERT_TRUE(result);

    auto [actual] = *result;
    EXPECT_EQ(actual, GetParam());
}

constexpr std::int32_t int32_numbers[] = {
    0,
    1,
    std::numeric_limits<std::int8_t>::min(),
    std::numeric_limits<std::int8_t>::min() + 1,
    std::numeric_limits<std::int8_t>::max(),
    std::numeric_limits<std::int8_t>::max() - 1,
    42,
    -42,
    std::numeric_limits<std::int16_t>::max(),
    std::numeric_limits<std::int16_t>::min(),
    std::numeric_limits<std::int16_t>::max() - 1,
    std::numeric_limits<std::int16_t>::min() + 1,
    std::numeric_limits<std::int32_t>::max(),
    std::numeric_limits<std::int32_t>::min()
};
INSTANTIATE_TEST_SUITE_P(SomeValuesTest, msgpack23_int32, testing::ValuesIn(int32_numbers));

TEST(msgpack23, int32Packing) {
    for (std::int32_t i = -10; i < 10; ++i) {
        std::vector<std::byte> data{};
        auto const inserter = std::back_insert_iterator(data);
        msgpack23::Packer packer{inserter};

        auto const expected =
            static_cast<std::int32_t>(i * (std::numeric_limits<std::int32_t>::max() / 10));

        ASSERT_TRUE(packer.pack(expected));

        msgpack23::Unpacker unpacker{data};
        std::int32_t actual{};

        ASSERT_TRUE(unpacker.unpack(actual));

        EXPECT_EQ(actual, expected);
    }
}
}  // namespace

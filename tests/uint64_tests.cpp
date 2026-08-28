//
// Created by Rene Windegger on 14/02/2025.
//

#include <gtest/gtest.h>
#include <msgpack23/msgpack23.hpp>

namespace {
class msgpack23_uint64 : public testing::TestWithParam<std::uint64_t> {};

struct UInt64Struct {
    std::uint64_t uint64;

    template<class T>
    msgpack23::PackResult<void> pack(T& packer) const {
        return packer.pack(uint64);
    }

    template<class T>
    msgpack23::UnpackResult<void> unpack(T& unpacker) {
        return unpacker.unpack(uint64);
    }
};

TEST_P(msgpack23_uint64, intTest) {
    UInt64Struct const testIntStruct{GetParam()};
    std::vector<std::byte> data{};
    auto const inserter = std::back_insert_iterator(data);

    ASSERT_TRUE(msgpack23::pack(inserter, testIntStruct));

    auto result = msgpack23::unpack<UInt64Struct>(data);
    ASSERT_TRUE(result);

    auto [uint64] = *result;
    EXPECT_EQ(uint64, GetParam());
}

constexpr std::uint64_t uint64_numbers[] = {
    0,
    1,
    std::numeric_limits<std::int8_t>::max(),
    std::numeric_limits<std::int8_t>::max() - 1,
    42,
    0x81,
    std::numeric_limits<std::int16_t>::max(),
    std::numeric_limits<std::int16_t>::max() - 1,
    std::numeric_limits<std::int32_t>::max(),
    std::numeric_limits<std::int32_t>::max() - 1,
    std::numeric_limits<std::int64_t>::max(),
    std::numeric_limits<std::int64_t>::max() - 1,
    std::numeric_limits<std::uint64_t>::max(),
};
INSTANTIATE_TEST_SUITE_P(SomeValuesTest, msgpack23_uint64, testing::ValuesIn(uint64_numbers));

TEST(msgpack23, uint64Packing) {
    constexpr auto iterations = 200U;
    for (std::uint64_t i = 0; i < iterations; ++i) {
        std::vector<std::byte> data{};
        auto const inserter = std::back_insert_iterator(data);
        msgpack23::Packer packer{inserter};

        auto const expected = static_cast<std::uint64_t>(
            i * (std::numeric_limits<std::uint64_t>::max() / iterations)
        );

        ASSERT_TRUE(packer.pack(expected));

        msgpack23::Unpacker unpacker{data};
        std::uint64_t actual{};

        ASSERT_TRUE(unpacker.unpack(actual));

        EXPECT_EQ(actual, expected);
    }
}
}  // namespace

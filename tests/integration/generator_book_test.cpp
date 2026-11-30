#include <gtest/gtest.h>

#include <sstream>

#include "mdfeed/book_manager.hpp"
#include "mdfeed/feed_file.hpp"
#include "mdfeed/generator.hpp"

namespace mdfeed {

TEST(GeneratorBook, TwentySeedsProduceValidOrderFlow) {
  for (std::uint64_t seed = 0; seed < 20; ++seed) {
    SCOPED_TRACE(seed);
    std::stringstream feed(std::ios::in | std::ios::out | std::ios::binary);
    GenerateOptions options;
    options.symbols = 8;
    options.messages = 4000;
    options.seed = seed;
    MessageCounts counts{};
    ASSERT_EQ(generate_feed(feed, options, counts), GenerateResult::ok);

    BookManager<> manager(8, 1024, 4096);
    FeedPacket stored;
    DecodedPacket decoded;
    FeedResult result;
    while ((result = read_feed_packet(feed, stored)) == FeedResult::ok) {
      ASSERT_EQ(decode_packet(stored.view(), decoded), DecodeError::none);
      for (std::size_t i = 0; i < decoded.header.count; ++i) {
        ASSERT_EQ(manager.apply(decoded.messages[i]), ApplyResult::ok);
      }
    }
    EXPECT_EQ(result, FeedResult::end);
    EXPECT_EQ(manager.symbols().size(), options.symbols);
    for (const auto count : manager.rejections()) {
      EXPECT_EQ(count, 0U);
    }
  }
}

}  // namespace mdfeed

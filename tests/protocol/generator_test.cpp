#include "mdfeed/generator.hpp"

#include <gtest/gtest.h>

#include <numeric>
#include <sstream>

#include "mdfeed/feed_file.hpp"

namespace mdfeed {

TEST(Generator, SameSeedProducesIdenticalFeedAndDifferentSeedsChangeIt) {
  std::ostringstream first;
  std::ostringstream second;
  std::ostringstream third;
  auto options = GenerateOptions{.symbols = 4, .messages = 5000, .seed = 43};
  MessageCounts first_counts;
  MessageCounts second_counts;
  MessageCounts third_counts;
  ASSERT_EQ(generate_feed(first, options, first_counts), GenerateResult::ok);
  ASSERT_EQ(generate_feed(second, options, second_counts), GenerateResult::ok);
  ASSERT_EQ(generate_feed(third, {.symbols = 4, .messages = 5000, .seed = 44}, third_counts),
            GenerateResult::ok);
  EXPECT_EQ(first.view(), second.view());
  EXPECT_EQ(first_counts, second_counts);
  EXPECT_NE(first.view(), third.view());
}

TEST(Generator, CountsInSummaryMatchAllDecodedMessages) {
  std::stringstream feed;
  const auto options = GenerateOptions{.symbols = 7, .messages = 10000, .seed = 67};
  MessageCounts summary_counts;
  ASSERT_EQ(generate_feed(feed, options, summary_counts), GenerateResult::ok);
  MessageCounts decoded_counts{};
  FeedPacket packet;
  DecodedPacket decoded;
  std::uint64_t next_sequence = 1;
  FeedResult result;
  bool closed = false;
  while ((result = read_feed_packet(feed, packet)) == FeedResult::ok) {
    ASSERT_EQ(decode_packet(packet.view(), decoded), DecodeError::none);
    EXPECT_EQ(decoded.header.sequence, next_sequence);
    for (const auto& message : std::span(decoded.messages).first(decoded.header.count)) {
      EXPECT_FALSE(closed);
      ++decoded_counts[message.index()];
      if (next_sequence == 1) {
        ASSERT_TRUE(std::holds_alternative<SystemEvent>(message));
        EXPECT_EQ(std::get<SystemEvent>(message).event_code, 'O');
      } else if (next_sequence <= 1U + options.symbols) {
        ASSERT_TRUE(std::holds_alternative<SymbolDirectory>(message));
        EXPECT_EQ(std::get<SymbolDirectory>(message).locate, next_sequence - 1);
      } else if (const auto* event = std::get_if<SystemEvent>(&message)) {
        EXPECT_EQ(event->event_code, 'C');
        closed = true;
      }
      ++next_sequence;
    }
  }
  EXPECT_EQ(result, FeedResult::end);
  EXPECT_TRUE(closed);
  EXPECT_EQ(decoded_counts[0], 2U);
  EXPECT_EQ(decoded_counts[1], options.symbols);
  EXPECT_EQ(std::accumulate(decoded_counts.begin() + 2, decoded_counts.end(), std::uint64_t{0}),
            options.messages);
  EXPECT_EQ(decoded_counts, summary_counts);

  std::ostringstream summary;
  write_message_counts(summary, summary_counts);
  std::ostringstream expected;
  expected << "{\"S\":2,\"R\":7,\"A\":" << decoded_counts[2] << ",\"E\":" << decoded_counts[3]
           << ",\"X\":" << decoded_counts[4] << ",\"D\":" << decoded_counts[5]
           << ",\"U\":" << decoded_counts[6] << "}";
  EXPECT_EQ(summary.view(), expected.view());
}

TEST(Generator, HonorsCustomMixAndRejectsInvalidOptions) {
  std::ostringstream feed;
  MessageCounts counts;
  EXPECT_EQ(generate_feed(feed, {.symbols = 0}, counts), GenerateResult::invalid_options);
  EXPECT_EQ(generate_feed(feed, {.mix = {0, 0, 0, 0}}, counts), GenerateResult::invalid_options);
  EXPECT_TRUE(feed.view().empty());
  ASSERT_EQ(generate_feed(feed, {.symbols = 2, .messages = 300, .mix = {1, 0, 0, 0}}, counts),
            GenerateResult::ok);
  EXPECT_EQ(counts, (MessageCounts{2, 2, 300, 0, 0, 0, 0}));
}

}  // namespace mdfeed

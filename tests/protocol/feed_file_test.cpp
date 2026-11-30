#include "mdfeed/feed_file.hpp"

#include <gtest/gtest.h>

#include <sstream>

namespace mdfeed {

TEST(FeedFile, WritesAndReadsConsecutiveRecords) {
  std::array<std::byte, max_packet_size> bytes{};
  bytes.back() = std::byte{0x9f};
  std::stringstream stream;
  EXPECT_EQ(write_feed_packet(stream, bytes), FeedResult::ok);
  EXPECT_EQ(write_feed_packet(stream, std::span(bytes).first(packet_header_size)), FeedResult::ok);
  EXPECT_EQ(stream.str().substr(0, 2), "\x05\x78");

  FeedPacket packet;
  EXPECT_EQ(read_feed_packet(stream, packet), FeedResult::ok);
  EXPECT_EQ(packet.size, bytes.size());
  EXPECT_EQ(packet.bytes.back(), bytes.back());
  EXPECT_EQ(read_feed_packet(stream, packet), FeedResult::ok);
  EXPECT_EQ(packet.size, packet_header_size);
  EXPECT_EQ(read_feed_packet(stream, packet), FeedResult::end);
  EXPECT_EQ(packet.size, 0U);
}

TEST(FeedFile, DistinguishesBadRecordsAndIoErrors) {
  FeedPacket packet;
  std::istringstream short_prefix(std::string("\x00", 1));
  EXPECT_EQ(read_feed_packet(short_prefix, packet), FeedResult::truncated);
  std::istringstream short_packet(std::string("\x00\x14", 2));
  EXPECT_EQ(read_feed_packet(short_packet, packet), FeedResult::truncated);
  std::istringstream small_packet(std::string("\x00\x13", 2));
  EXPECT_EQ(read_feed_packet(small_packet, packet), FeedResult::invalid_length);
  std::istringstream large_packet(std::string("\x05\x79", 2));
  EXPECT_EQ(read_feed_packet(large_packet, packet), FeedResult::invalid_length);
  std::istringstream read_failure;
  read_failure.setstate(std::ios::badbit);
  EXPECT_EQ(read_feed_packet(read_failure, packet), FeedResult::io_error);
  std::ostringstream write_failure;
  write_failure.setstate(std::ios::badbit);
  EXPECT_EQ(write_feed_packet(write_failure, {}), FeedResult::invalid_length);
  EXPECT_EQ(write_feed_packet(write_failure, std::span(packet.bytes).first(packet_header_size)),
            FeedResult::io_error);
}

}  // namespace mdfeed

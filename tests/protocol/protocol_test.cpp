#include "mdfeed/protocol.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>

namespace mdfeed {

constexpr PacketHeader header = {
    {'T', 'E', 'S', 'T', ' ', ' ', ' ', ' ', ' ', ' '}, 0x0102030405060708ULL, 1};
constexpr std::array<Message, 7> messages = {
    SystemEvent{123, 'O'},
    SymbolDirectory{3, {'A', 'B', 'C', ' ', ' ', ' ', ' ', ' '}},
    AddOrder{3, 100, 0x1122334455667788ULL, Side::bid, 0x89abcdef, 0x12345678},
    OrderExecuted{3, 101, 41, 12, 5},
    OrderCancel{3, 102, 41, 9},
    OrderDelete{3, 103, 41},
    OrderReplace{3, 104, 41, 42, 10, 50},
};
constexpr std::array<std::size_t, 7> lengths{10, 11, 28, 31, 23, 19, 35};
constexpr std::array<char, 7> types{'S', 'R', 'A', 'E', 'X', 'D', 'U'};

TEST(Protocol, RoundTripsEveryMessageType) {
  std::array<std::byte, max_packet_size> bytes{};
  DecodedPacket decoded;
  for (std::size_t i = 0; i < messages.size(); ++i) {
    SCOPED_TRACE(types[i]);
    const auto size = encode_packet(header, {&messages[i], 1}, bytes);
    ASSERT_EQ(size, packet_header_size + 2 + lengths[i]);
    EXPECT_EQ(bytes[20], std::byte{0});
    EXPECT_EQ(bytes[21], static_cast<std::byte>(lengths[i]));
    EXPECT_EQ(bytes[22], static_cast<std::byte>(types[i]));
    ASSERT_EQ(decode_packet(std::span(bytes).first(size), decoded), DecodeError::none);
    EXPECT_EQ(decoded.header.session, header.session);
    EXPECT_EQ(decoded.header.sequence, header.sequence);
    EXPECT_EQ(decoded.header.count, header.count);
    EXPECT_EQ(decoded.messages[0], messages[i]);
  }
}

TEST(Protocol, EncodesKnownBigEndianFields) {
  std::array<std::byte, max_packet_size> bytes{};
  ASSERT_EQ(encode_packet(header, {&messages[2], 1}, bytes), 50U);
  const unsigned char expected[] = {
      'T',  'E',  'S', 'T',  ' ',  ' ',  ' ',  ' ',  ' ',  ' ',  1,    2,    3,
      4,    5,    6,   7,    8,    0,    1,    0,    28,   'A',  0,    3,    0,
      0,    0,    0,   0,    0,    0,    100,  0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
      0x77, 0x88, 'B', 0x89, 0xab, 0xcd, 0xef, 0x12, 0x34, 0x56, 0x78,
  };
  for (std::size_t i = 0; i < std::size(expected); ++i) {
    EXPECT_EQ(bytes[i], static_cast<std::byte>(expected[i])) << i;
  }
}

TEST(Protocol, HandlesHeartbeatsAndMaximumMessageCount) {
  std::array<std::byte, max_packet_size + 1> bytes{};
  DecodedPacket decoded;
  auto packet = header;
  packet.count = 0;
  ASSERT_EQ(encode_packet(packet, {}, bytes), packet_header_size);
  EXPECT_EQ(decode_packet(std::span(bytes).first(packet_header_size), decoded), DecodeError::none);
  EXPECT_EQ(decoded.header.count, 0U);

  std::array<Message, max_packet_messages + 1> events{};
  events.fill(SystemEvent{0, 'O'});
  packet.count = max_packet_messages;
  ASSERT_EQ(encode_packet(packet, std::span(events).first(packet.count), bytes), max_packet_size);
  EXPECT_EQ(decode_packet(std::span(bytes).first(max_packet_size), decoded), DecodeError::none);
  EXPECT_EQ(decoded.header.count, max_packet_messages);
  ++packet.count;
  EXPECT_EQ(encode_packet(packet, events, bytes), 0U);
  EXPECT_EQ(encode_packet(header, {}, bytes), 0U);
}

TEST(Protocol, RejectsMalformedPackets) {
  std::array<std::byte, max_packet_size + 1> bytes{};
  DecodedPacket decoded;
  const auto size = encode_packet(header, {&messages[0], 1}, bytes);
  const auto backing = std::span(bytes);
  ASSERT_EQ(size, 32U);
  EXPECT_EQ(decode_packet(backing.first(19), decoded), DecodeError::truncated_header);
  EXPECT_EQ(decode_packet(backing, decoded), DecodeError::oversized_packet);
  EXPECT_EQ(decode_packet(backing.first(21), decoded), DecodeError::truncated_length);
  EXPECT_EQ(decode_packet(backing.first(31), decoded), DecodeError::truncated_message);
  EXPECT_EQ(decode_packet(backing.first(33), decoded), DecodeError::trailing_bytes);
  bytes[21] = std::byte{0};
  EXPECT_EQ(decode_packet(backing.first(size), decoded), DecodeError::wrong_length);
  bytes[21] = std::byte{9};
  EXPECT_EQ(decode_packet(backing.first(size), decoded), DecodeError::wrong_length);
  bytes[21] = std::byte{10};
  bytes[22] = std::byte{'?'};
  EXPECT_EQ(decode_packet(backing.first(size), decoded), DecodeError::unknown_type);
  bytes[22] = std::byte{'S'};
  bytes[31] = std::byte{'?'};
  EXPECT_EQ(decode_packet(backing.first(size), decoded), DecodeError::invalid_value);
}

TEST(Protocol, MutatedPacketsStayWithinTheInputSpan) {
  std::array<std::byte, max_packet_size> original{};
  auto packet = header;
  packet.count = messages.size();
  const auto size = encode_packet(packet, messages, original);
  ASSERT_GT(size, packet_header_size);
  std::mt19937 random(19221);
  DecodedPacket decoded;
  for (int trial = 0; trial < 12000; ++trial) {
    auto mutated = original;
    const auto length = trial % 3 == 0 ? random() % (size + 1) : size;
    for (std::size_t n = 1 + random() % 8; n > 0; --n) {
      mutated[random() % size] = static_cast<std::byte>(random() & 0xff);
    }
    const auto error = decode_packet(std::span(mutated).first(length), decoded);
    if (error == DecodeError::none) {
      ASSERT_LE(decoded.header.count, decoded.messages.size());
      std::array<std::byte, max_packet_size> rebuilt{};
      ASSERT_EQ(encode_packet(decoded.header,
                              std::span(decoded.messages).first(decoded.header.count), rebuilt),
                length);
      EXPECT_TRUE(std::equal(mutated.begin(), mutated.begin() + length, rebuilt.begin()));
    }
  }
}

}  // namespace mdfeed

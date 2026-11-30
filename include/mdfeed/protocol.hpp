#pragma once

#include <span>

#include "mdfeed/messages.hpp"

namespace mdfeed {

inline constexpr std::size_t packet_header_size = 20;
inline constexpr std::size_t max_packet_size = 1400;
inline constexpr std::size_t max_packet_messages = (max_packet_size - packet_header_size) / 12;

struct PacketHeader {
  std::array<char, 10> session;
  std::uint64_t sequence;
  std::uint16_t count;
};

enum class DecodeError {
  none,
  truncated_header,
  oversized_packet,
  truncated_length,
  truncated_message,
  unknown_type,
  wrong_length,
  invalid_value,
  trailing_bytes
};

struct DecodedPacket {
  PacketHeader header{};
  std::array<Message, max_packet_messages> messages{};
};

// Validates the packet size and reads the fixed header without inspecting messages.
DecodeError decode_header(std::span<const std::byte> bytes, PacketHeader& header) noexcept;
// Output is usable only on success. Encoding returns zero if input cannot fit,
// the message count differs from the header, or a side or event code is invalid.
DecodeError decode_packet(std::span<const std::byte> bytes, DecodedPacket& packet) noexcept;
std::size_t encode_packet(const PacketHeader& header, std::span<const Message> messages,
                          std::span<std::byte> output) noexcept;

}  // namespace mdfeed

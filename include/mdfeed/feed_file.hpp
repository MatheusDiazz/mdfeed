#pragma once

#include <istream>
#include <ostream>

#include "mdfeed/protocol.hpp"

namespace mdfeed {

enum class FeedResult { ok, end, truncated, invalid_length, io_error };

struct FeedPacket {
  std::array<std::byte, max_packet_size> bytes;
  std::size_t size = 0;
  std::span<const std::byte> view() const noexcept { return {bytes.data(), size}; }
};

// Binary streams are owned by the caller. End indicates EOF between records.
FeedResult read_feed_packet(std::istream& stream, FeedPacket& packet);
FeedResult write_feed_packet(std::ostream& stream, std::span<const std::byte> packet);

}  // namespace mdfeed

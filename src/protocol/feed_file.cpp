#include "mdfeed/feed_file.hpp"

#include "byte_order.hpp"

namespace mdfeed {

FeedResult read_feed_packet(std::istream& stream, FeedPacket& packet) {
  packet.size = 0;
  std::array<std::byte, 2> prefix;
  auto& input = stream.read(reinterpret_cast<char*>(prefix.data()), prefix.size());
  if (!input) {
    if (input.bad() || !input.eof()) {
      return FeedResult::io_error;
    }
    return input.gcount() == 0 ? FeedResult::end : FeedResult::truncated;
  }

  std::uint16_t size;
  WireReader(prefix.data()).field(size);
  if (size < packet_header_size || size > packet.bytes.size()) {
    return FeedResult::invalid_length;
  }
  if (!stream.read(reinterpret_cast<char*>(packet.bytes.data()), size)) {
    return stream.bad() || !stream.eof() ? FeedResult::io_error : FeedResult::truncated;
  }
  packet.size = size;
  return FeedResult::ok;
}

FeedResult write_feed_packet(std::ostream& stream, std::span<const std::byte> packet) {
  if (packet.size() < packet_header_size || packet.size() > max_packet_size) {
    return FeedResult::invalid_length;
  }
  std::array<std::byte, 2> prefix;
  WireWriter(prefix.data()).field(static_cast<std::uint16_t>(packet.size()));
  stream.write(reinterpret_cast<const char*>(prefix.data()), prefix.size());
  stream.write(reinterpret_cast<const char*>(packet.data()), packet.size());
  return stream ? FeedResult::ok : FeedResult::io_error;
}

}  // namespace mdfeed

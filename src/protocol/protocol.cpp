#include "mdfeed/protocol.hpp"

#include <algorithm>

#include "byte_order.hpp"
#include "message_size.hpp"

namespace mdfeed {

template <typename Cursor, typename... Fields>
static void transfer(Cursor& cursor, Fields&... fields) noexcept {
  (cursor.field(fields), ...);
}

// The same field order drives both directions. The payload length includes the
// type byte, but the type is dispatched before reading the remaining fields.
template <typename T>
struct WireMessage;

template <>
struct WireMessage<SystemEvent> {
  static constexpr auto type = MessageType::system;
  static constexpr std::uint16_t size = 10;
  static void fields(auto& c, auto& m) noexcept { transfer(c, m.timestamp, m.event_code); }
};

template <>
struct WireMessage<SymbolDirectory> {
  static constexpr auto type = MessageType::directory;
  static constexpr std::uint16_t size = 11;
  static void fields(auto& c, auto& m) noexcept { transfer(c, m.locate, m.symbol); }
};

template <>
struct WireMessage<AddOrder> {
  static constexpr auto type = MessageType::add;
  static constexpr std::uint16_t size = 28;
  static void fields(auto& c, auto& m) noexcept {
    transfer(c, m.locate, m.timestamp, m.order_id, m.side, m.shares, m.price);
  }
};

template <>
struct WireMessage<OrderExecuted> {
  static constexpr auto type = MessageType::execute;
  static constexpr std::uint16_t size = 31;
  static void fields(auto& c, auto& m) noexcept {
    transfer(c, m.locate, m.timestamp, m.order_id, m.executed_shares, m.match_id);
  }
};

template <>
struct WireMessage<OrderCancel> {
  static constexpr auto type = MessageType::cancel;
  static constexpr std::uint16_t size = 23;
  static void fields(auto& c, auto& m) noexcept {
    transfer(c, m.locate, m.timestamp, m.order_id, m.canceled_shares);
  }
};

template <>
struct WireMessage<OrderDelete> {
  static constexpr auto type = MessageType::remove;
  static constexpr std::uint16_t size = 19;
  static void fields(auto& c, auto& m) noexcept { transfer(c, m.locate, m.timestamp, m.order_id); }
};

template <>
struct WireMessage<OrderReplace> {
  static constexpr auto type = MessageType::replace;
  static constexpr std::uint16_t size = 35;
  static void fields(auto& c, auto& m) noexcept {
    transfer(c, m.locate, m.timestamp, m.orig_order_id, m.new_order_id, m.shares, m.price);
  }
};

static bool valid_fields(const auto&) noexcept { return true; }
static bool valid_fields(const SystemEvent& message) noexcept {
  return message.event_code == 'O' || message.event_code == 'C';
}
static bool valid_fields(const AddOrder& message) noexcept {
  return message.side == Side::bid || message.side == Side::ask;
}

template <typename T>
static DecodeError read_message(std::span<const std::byte> bytes, Message& output) noexcept {
  if (bytes.size() != WireMessage<T>::size) {
    return DecodeError::wrong_length;
  }
  T message{};
  WireReader reader(bytes.data() + 1);
  WireMessage<T>::fields(reader, message);
  if (!valid_fields(message)) {
    return DecodeError::invalid_value;
  }
  output = message;
  return DecodeError::none;
}

static DecodeError decode_message(std::span<const std::byte> bytes, Message& output) noexcept {
  if (bytes.empty()) {
    return DecodeError::wrong_length;
  }
  switch (static_cast<MessageType>(std::to_integer<char>(bytes.front()))) {
    case MessageType::system:
      return read_message<SystemEvent>(bytes, output);
    case MessageType::directory:
      return read_message<SymbolDirectory>(bytes, output);
    case MessageType::add:
      return read_message<AddOrder>(bytes, output);
    case MessageType::execute:
      return read_message<OrderExecuted>(bytes, output);
    case MessageType::cancel:
      return read_message<OrderCancel>(bytes, output);
    case MessageType::remove:
      return read_message<OrderDelete>(bytes, output);
    case MessageType::replace:
      return read_message<OrderReplace>(bytes, output);
  }
  return DecodeError::unknown_type;
}

DecodeError decode_header(std::span<const std::byte> bytes, PacketHeader& header) noexcept {
  if (bytes.size() < packet_header_size) {
    return DecodeError::truncated_header;
  }
  if (bytes.size() > max_packet_size) {
    return DecodeError::oversized_packet;
  }

  WireReader reader(bytes.data());
  transfer(reader, header.session, header.sequence, header.count);
  return DecodeError::none;
}

DecodeError decode_packet(std::span<const std::byte> bytes, DecodedPacket& packet) noexcept {
  auto& header = packet.header;
  const auto header_error = decode_header(bytes, header);
  if (header_error != DecodeError::none) {
    return header_error;
  }
  bytes = bytes.subspan(packet_header_size);

  for (std::size_t i = 0; i < header.count; ++i) {
    if (bytes.size() < sizeof(std::uint16_t)) {
      return DecodeError::truncated_length;
    }
    std::uint16_t length;
    WireReader(bytes.data()).field(length);
    bytes = bytes.subspan(sizeof(length));
    if (length > bytes.size() || i >= packet.messages.size()) {
      return DecodeError::truncated_message;
    }
    const auto error = decode_message(bytes.first(length), packet.messages[i]);
    if (error != DecodeError::none) {
      return error;
    }
    bytes = bytes.subspan(length);
  }
  return bytes.empty() ? DecodeError::none : DecodeError::trailing_bytes;
}

std::size_t framed_message_size(const Message& message) noexcept {
  return std::visit(
      [](const auto& fields) -> std::size_t {
        using Wire = WireMessage<std::remove_cvref_t<decltype(fields)>>;
        return sizeof(Wire::size) + Wire::size;
      },
      message);
}

std::size_t encode_packet(const PacketHeader& header, std::span<const Message> messages,
                          std::span<std::byte> output) noexcept {
  const auto capacity = std::min(output.size(), max_packet_size);
  if (capacity < packet_header_size || header.count != messages.size()) {
    return 0;
  }
  WireWriter writer(output.data());
  transfer(writer, header.session, header.sequence, header.count);
  std::size_t size = packet_header_size;
  for (const Message& message : messages) {
    const auto written = std::visit(
        [&writer, available = capacity - size](const auto& fields) -> std::size_t {
          using Wire = WireMessage<std::remove_cvref_t<decltype(fields)>>;
          constexpr std::size_t required = sizeof(Wire::size) + Wire::size;
          if (required > available || !valid_fields(fields)) {
            return 0;
          }
          writer.field(Wire::size);
          writer.field(static_cast<char>(Wire::type));
          Wire::fields(writer, fields);
          return required;
        },
        message);
    if (written == 0) {
      return 0;
    }
    size += written;
  }
  return size;
}

}  // namespace mdfeed

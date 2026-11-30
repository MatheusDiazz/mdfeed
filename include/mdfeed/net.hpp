#pragma once

#include <memory>
#include <string_view>

#include "mdfeed/protocol.hpp"

namespace mdfeed {

struct ReceiveResult {
  std::span<const std::span<const std::byte>> packets;
  int error;
};

class UdpSender {
 public:
  UdpSender();
  ~UdpSender();
  UdpSender(const UdpSender&) = delete;
  UdpSender& operator=(const UdpSender&) = delete;
  int open(std::string_view address, std::uint16_t port);
  int send(std::span<const std::byte> packet) noexcept;

 private:
  int fd_ = -1;
};

class UdpReceiver {
 public:
  UdpReceiver();
  ~UdpReceiver();
  UdpReceiver(const UdpReceiver&) = delete;
  UdpReceiver& operator=(const UdpReceiver&) = delete;
  // Port zero binds an ephemeral port. Timeout zero waits indefinitely.
  int open(std::string_view address, std::uint16_t port, int buffer_bytes, int timeout_ms = 0);
  std::uint16_t local_port() const noexcept;
  // Packet views are valid until the next receive. Errors use errno values.
  ReceiveResult receive() noexcept;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace mdfeed

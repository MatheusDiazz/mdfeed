#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <utility>

#include "mdfeed/net.hpp"

namespace mdfeed {
namespace {

int parse_address(std::string_view address, std::uint16_t port, sockaddr_in& endpoint) noexcept {
  if (address.empty() || address.size() >= INET_ADDRSTRLEN ||
      address.find('\0') != std::string_view::npos) {
    return EINVAL;
  }
  char text[INET_ADDRSTRLEN]{};
  std::memcpy(text, address.data(), address.size());
  endpoint.sin_family = AF_INET;
  endpoint.sin_port = htons(port);
  const int result = inet_pton(AF_INET, text, &endpoint.sin_addr);
  return result == 1 ? 0 : result == 0 ? EINVAL : errno;
}

// Used while configuring the socket so every failed setup closes its descriptor.
struct Socket {
  int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  ~Socket() {
    if (fd >= 0) {
      ::close(fd);
    }
  }
};

}  // namespace

UdpSender::UdpSender() = default;
UdpSender::~UdpSender() {
  if (fd_ >= 0) {
    ::close(fd_);
  }
}

int UdpSender::open(std::string_view address, std::uint16_t port) {
  if (fd_ >= 0) {
    return EALREADY;
  }
  sockaddr_in endpoint{};
  const int error = parse_address(address, port, endpoint);
  if (error != 0 || port == 0) {
    return error != 0 ? error : EINVAL;
  }

  Socket socket;
  if (socket.fd < 0) {
    return errno;
  }
  if (::connect(socket.fd, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) < 0) {
    return errno;
  }
  fd_ = std::exchange(socket.fd, -1);
  return 0;
}

int UdpSender::send(std::span<const std::byte> packet) noexcept {
  if (packet.size() > max_packet_size) {
    return EMSGSIZE;
  }
  ssize_t written;
  do {
    written = ::send(fd_, packet.data(), packet.size(), 0);
  } while (written < 0 && errno == EINTR);
  return written < 0 ? errno : 0;
}

struct UdpReceiver::State {
  static constexpr std::size_t batch_size = 32;
  std::array<std::array<std::byte, max_packet_size>, batch_size> buffers;
  std::array<iovec, batch_size> iov{};
  std::array<mmsghdr, batch_size> messages{};
  std::array<std::span<const std::byte>, batch_size> views{};
  int fd = -1;
  std::uint16_t port = 0;

  State() {
    for (std::size_t i = 0; i < batch_size; ++i) {
      iov[i] = {buffers[i].data(), buffers[i].size()};
      messages[i].msg_hdr.msg_iov = &iov[i];
      messages[i].msg_hdr.msg_iovlen = 1;
    }
  }

  ~State() {
    if (fd >= 0) {
      ::close(fd);
    }
  }
};

UdpReceiver::UdpReceiver() : state_(std::make_unique<State>()) {}
UdpReceiver::~UdpReceiver() = default;

int UdpReceiver::open(std::string_view address, std::uint16_t port, int buffer_bytes,
                      int timeout_ms) {
  if (state_->fd >= 0) {
    return EALREADY;
  }
  if (buffer_bytes <= 0 || timeout_ms < 0) {
    return EINVAL;
  }
  sockaddr_in endpoint{};
  const int error = parse_address(address, port, endpoint);
  if (error != 0) {
    return error;
  }

  Socket socket;
  if (socket.fd < 0) {
    return errno;
  }
  const timeval timeout{timeout_ms / 1000, (timeout_ms % 1000) * 1000L};
  if (::setsockopt(socket.fd, SOL_SOCKET, SO_RCVBUF, &buffer_bytes, sizeof(buffer_bytes)) < 0 ||
      ::setsockopt(socket.fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 ||
      ::bind(socket.fd, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) < 0) {
    return errno;
  }
  socklen_t length = sizeof(endpoint);
  if (::getsockname(socket.fd, reinterpret_cast<sockaddr*>(&endpoint), &length) < 0) {
    return errno;
  }
  state_->port = ntohs(endpoint.sin_port);
  state_->fd = std::exchange(socket.fd, -1);
  return 0;
}

std::uint16_t UdpReceiver::local_port() const noexcept { return state_->port; }

ReceiveResult UdpReceiver::receive() noexcept {
  // Wait for the first datagram, then drain those already queued without waiting for a full batch.
  const int count =
      ::recvmmsg(state_->fd, state_->messages.data(), State::batch_size, MSG_WAITFORONE, nullptr);
  if (count < 0) {
    return {{}, errno};
  }
  for (int i = 0; i < count; ++i) {
    const auto& msg = state_->messages[i];
    // Present an oversized datagram as malformed without ever exposing its truncated prefix.
    if ((msg.msg_hdr.msg_flags & MSG_TRUNC) != 0) {
      state_->views[i] = {};
    } else {
      state_->views[i] = {state_->buffers[i].data(), msg.msg_len};
    }
  }
  return {std::span(state_->views).first(static_cast<std::size_t>(count)), 0};
}

}  // namespace mdfeed

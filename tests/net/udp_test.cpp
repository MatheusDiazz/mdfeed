#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>

#include "mdfeed/net.hpp"

namespace mdfeed {
namespace {

TEST(Udp, SendsTwoDatagramsOverLoopback) {
  UdpReceiver receiver;
  ASSERT_EQ(receiver.open("127.0.0.1", 0, 262144, 500), 0);
  ASSERT_NE(receiver.local_port(), 0);
  UdpSender sender;
  ASSERT_EQ(sender.open("127.0.0.1", receiver.local_port()), 0);
  const std::array first{std::byte{1}, std::byte{2}};
  const std::array second{std::byte{3}, std::byte{4}, std::byte{5}};
  ASSERT_EQ(sender.send(first), 0);
  ASSERT_EQ(sender.send(second), 0);

  const auto received = receiver.receive();
  ASSERT_EQ(received.error, 0);
  ASSERT_EQ(received.packets.size(), 2U);
  EXPECT_TRUE(std::ranges::equal(received.packets[0], first));
  EXPECT_TRUE(std::ranges::equal(received.packets[1], second));
}

TEST(Udp, OversizedDatagramRemainsDistinguishableFromShortHeaders) {
  UdpReceiver receiver;
  ASSERT_EQ(receiver.open("127.0.0.1", 0, 262144, 500), 0);

  // Bypass the sender wrapper, which rejects oversize datagrams before sending.
  const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  ASSERT_GE(fd, 0);
  sockaddr_in endpoint{};
  endpoint.sin_family = AF_INET;
  endpoint.sin_port = htons(receiver.local_port());
  endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const std::array<std::byte, max_packet_size + 100> oversized{};
  const auto sent = ::sendto(fd, oversized.data(), oversized.size(), 0,
                             reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint));
  ::close(fd);
  ASSERT_EQ(sent, static_cast<ssize_t>(oversized.size()));

  const auto received = receiver.receive();
  ASSERT_EQ(received.error, 0);
  ASSERT_EQ(received.packets.size(), 1U);
  EXPECT_EQ(received.packets.front().size(), max_packet_size + 1);
}

TEST(Udp, ReportsInvalidSettingsAndReceiveTimeout) {
  UdpReceiver receiver;
  EXPECT_EQ(receiver.open("bad", 0, 262144, 50), EINVAL);
  EXPECT_EQ(receiver.open("127.0.0.1", 0, 0), EINVAL);
  ASSERT_EQ(receiver.open("127.0.0.1", 0, 262144, 50), 0);
  EXPECT_EQ(receiver.open("127.0.0.1", 0, 262144), EALREADY);
  const auto result = receiver.receive();
  EXPECT_EQ(result.error, EAGAIN);
  EXPECT_TRUE(result.packets.empty());

  UdpSender sender;
  EXPECT_EQ(sender.open("127.0.0.1", 0), EINVAL);
  EXPECT_EQ(sender.send({}), EBADF);
  const std::array<std::byte, max_packet_size + 1> oversized{};
  EXPECT_EQ(sender.send(oversized), EMSGSIZE);
}

}  // namespace
}  // namespace mdfeed

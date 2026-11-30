#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>

#include "mdfeed/feed_file.hpp"
#include "mdfeed/net.hpp"
#include "mdfeed/sequence_tracker.hpp"

namespace mdfeed {
namespace {

struct Options {
  std::string_view file;
  std::string_view address = "127.0.0.1";
  std::string_view drop_log = "drops.log";
  std::uint16_t port = 9000;
  std::uint64_t seed = 1;
  std::optional<double> rate;
  bool max = false;
  double drop = 0;
  double reorder = 0;
};

template <typename T>
bool parse_number(std::string_view text, T& value) {
  const auto [end, error] = std::from_chars(text.begin(), text.end(), value);
  return error == std::errc{} && end == text.end();
}

bool parse_probability(std::string_view text, double& value) {
  return parse_number(text, value) && value >= 0 && value <= 1;
}

bool parse_options(int argc, char** argv, Options& options) {
  for (int i = 1; i < argc; ++i) {
    const std::string_view option = argv[i];
    if (option == "--max") {
      options.max = true;
      continue;
    }
    if (++i == argc) {
      return false;
    }
    const std::string_view value = argv[i];
    if (option == "--file") {
      options.file = value;
    } else if (option == "--address") {
      options.address = value;
    } else if (option == "--port") {
      if (!parse_number(value, options.port) || options.port == 0) {
        return false;
      }
    } else if (option == "--seed") {
      if (!parse_number(value, options.seed)) {
        return false;
      }
    } else if (option == "--rate") {
      double rate;
      if (!parse_number(value, rate) || !std::isfinite(rate) || rate <= 0 ||
          !std::isfinite(max_packet_messages / rate)) {
        return false;
      }
      options.rate = rate;
    } else if (option == "--drop-rate") {
      if (!parse_probability(value, options.drop)) {
        return false;
      }
    } else if (option == "--reorder") {
      if (!parse_probability(value, options.reorder)) {
        return false;
      }
    } else if (option == "--drop-log") {
      options.drop_log = value;
    } else {
      return false;
    }
  }
  return !options.file.empty() && !options.drop_log.empty() &&
         options.max != options.rate.has_value();
}

class DropLog {
 public:
  explicit DropLog(std::ostream& output) : output_(output) {}

  void append(std::uint64_t start, std::uint16_t count) {
    if (range_ && range_->start + range_->length == start) {
      range_->length += count;
      return;
    }
    flush_range();
    range_ = SequenceGap{start, count};
  }

  bool finish() {
    flush_range();
    output_.flush();
    return static_cast<bool>(output_);
  }

 private:
  void flush_range() {
    if (range_) {
      output_ << range_->start << ' ' << range_->length << '\n';
      range_.reset();
    }
  }

  std::ostream& output_;
  std::optional<SequenceGap> range_;
};

bool send(UdpSender& sender, std::span<const std::byte> packet) {
  const int error = sender.send(packet);
  if (error != 0) {
    std::cerr << "send: " << std::strerror(error) << '\n';
  }
  return error == 0;
}

bool heartbeat(UdpSender& sender, PacketHeader header) {
  header.count = 0;
  std::array<std::byte, packet_header_size> bytes{};
  const auto size = encode_packet(header, {}, bytes);
  return size != 0 && send(sender, std::span(bytes).first(size));
}

bool protected_packet(const DecodedPacket& packet) {
  return packet.header.count == 0 ||
         std::ranges::any_of(std::span(packet.messages).first(packet.header.count),
                             [](const Message& message) {
                               return std::holds_alternative<SystemEvent>(message) ||
                                      std::holds_alternative<SymbolDirectory>(message);
                             });
}

class Pacer {
 public:
  explicit Pacer(std::optional<double> rate) : rate_(rate) {}

  // A slow feed still sends heartbeats. Their sequence stops at the earliest held packet.
  bool wait(UdpSender& sender, const PacketHeader& header) const {
    constexpr std::chrono::duration<double> heartbeat_interval{0.25};
    while (rate_) {
      const std::chrono::duration<double> elapsed = Clock::now() - start_;
      const auto remaining = deadline_ - elapsed;
      if (remaining <= heartbeat_interval) {
        std::this_thread::sleep_for(remaining);
        break;
      }
      std::this_thread::sleep_for(heartbeat_interval);
      if (!heartbeat(sender, header)) {
        return false;
      }
    }
    return true;
  }

  void advance(std::uint16_t count) {
    if (rate_) {
      deadline_ += std::chrono::duration<double>(count / *rate_);
    }
  }

 private:
  using Clock = std::chrono::steady_clock;
  const std::optional<double> rate_;
  const Clock::time_point start_ = Clock::now();
  std::chrono::duration<double> deadline_{};
};

struct HeldPacket {
  FeedPacket packet;
  std::uint64_t sequence;
};

bool replay(std::istream& input, DropLog& drop_log, UdpSender& sender, const Options& options) {
  std::mt19937_64 rng(options.seed);
  std::bernoulli_distribution drop(options.drop);
  std::bernoulli_distribution reorder(options.reorder);
  Pacer pacing(options.rate);
  std::optional<HeldPacket> held;
  std::optional<PacketHeader> next;
  FeedPacket record{};
  while (true) {
    const auto read = read_feed_packet(input, record);
    if (read == FeedResult::end) {
      break;
    }
    DecodedPacket packet;
    if (read != FeedResult::ok || decode_packet(record.view(), packet) != DecodeError::none) {
      std::cerr << "invalid feed packet\n";
      return false;
    }
    const auto [session, sequence, count] = packet.header;
    if (sequence > std::numeric_limits<std::uint64_t>::max() - count ||
        (next && (sequence != next->sequence || session != next->session))) {
      std::cerr << "replay requires a contiguous single session\n";
      return false;
    }
    if (!pacing.wait(sender, {session, held ? held->sequence : sequence, 0})) {
      return false;
    }
    pacing.advance(count);
    next = PacketHeader{session, sequence + count, 0};

    if (protected_packet(packet)) {
      if (held && !send(sender, held->packet.view())) {
        return false;
      }
      held.reset();
      if (!send(sender, record.view())) {
        return false;
      }
    } else if (drop(rng)) {
      drop_log.append(sequence, count);
    } else if (held) {
      if (!send(sender, record.view()) || !send(sender, held->packet.view())) {
        return false;
      }
      held.reset();
    } else if (reorder(rng)) {
      held = HeldPacket{record, sequence};
    } else if (!send(sender, record.view())) {
      return false;
    }
  }

  if (!next) {
    std::cerr << "empty feed\n";
    return false;
  }
  if (!drop_log.finish()) {
    std::cerr << "failed to write drop log\n";
    return false;
  }
  return (!held || send(sender, held->packet.view())) && heartbeat(sender, *next);
}

int run(int argc, char** argv) {
  Options options;
  if (!parse_options(argc, argv, options)) {
    std::cerr << "Usage: mdreplay --file PATH [--address IPv4] [--port N] "
                 "(--rate MSGS_PER_SECOND | --max) [--drop-rate P] [--reorder P] "
                 "[--seed N] [--drop-log PATH]\n";
    return 2;
  }
  const std::string input_path(options.file);
  const std::string log_path(options.drop_log);
  std::ifstream input(input_path, std::ios::binary);
  if (!input) {
    std::cerr << "cannot open feed file\n";
    return 1;
  }
  std::error_code path_error;
  if (input_path == log_path || std::filesystem::equivalent(input_path, log_path, path_error)) {
    std::cerr << "feed and drop log paths must differ\n";
    return 1;
  }
  std::ofstream output(log_path);
  if (!output) {
    std::cerr << "cannot open drop log\n";
    return 1;
  }
  UdpSender sender;
  if (const int error = sender.open(options.address, options.port); error != 0) {
    std::cerr << "socket setup: " << std::strerror(error) << '\n';
    return 1;
  }
  DropLog drop_log(output);
  return replay(input, drop_log, sender, options) ? 0 : 1;
}

}  // namespace
}  // namespace mdfeed

int main(int argc, char** argv) { return mdfeed::run(argc, argv); }

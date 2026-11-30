#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdfeed/book_manager.hpp"
#include "mdfeed/feed_file.hpp"
#include "mdfeed/generator.hpp"
#include "mdfeed/net.hpp"
#include "mdfeed/sequence_tracker.hpp"

namespace mdfeed {
namespace {

constexpr std::array decode_names{
    "none",         "truncated_header", "oversized_packet", "truncated_length", "truncated_message",
    "unknown_type", "wrong_length",     "invalid_value",    "trailing_bytes"};
constexpr std::array apply_names{
    "ok",       "unknown_locate",       "unknown_order", "duplicate_order", "invalid_quantity",
    "capacity", "conflicting_directory"};
static_assert(apply_names.size() == static_cast<std::size_t>(ApplyResult::count));
constexpr std::array feed_names{"ok", "end", "truncated_feed", "invalid_feed_length",
                                "feed_io_error"};

void print_level(std::ostream& output, std::optional<Level> level) {
  if (level) {
    output << "{\"price\":" << level->price << ",\"shares\":" << level->shares
           << ",\"orders\":" << level->order_count << '}';
  } else {
    output << "null";
  }
}

void print_symbol(std::ostream& output, const SymbolDirectory& directory) {
  std::string_view symbol(directory.symbol.data(), directory.symbol.size());
  const auto last = symbol.find_last_not_of(' ');
  symbol = last == std::string_view::npos ? std::string_view{} : symbol.substr(0, last + 1);
  constexpr std::string_view hex = "0123456789abcdef";
  output << '"';
  for (const unsigned char character : symbol) {
    if (character == '"' || character == '\\') {
      output << '\\' << character;
    } else if (character < 32 || character >= 127) {
      output << "\\u00" << hex[character >> 4] << hex[character & 15];
    } else {
      output << character;
    }
  }
  output << '"';
}

class Handler {
 public:
  void apply(const DecodedPacket& packet) noexcept {
    for (std::size_t i = 0; i < packet.header.count; ++i) {
      const auto& message = packet.messages[i];
      ++counts_[message.index()];
      ++total_;
      manager_.apply(message);
    }
  }

  void reject_session() noexcept { ++wrong_session_; }

  void reject(DecodeError error) noexcept { ++decode_rejections_[static_cast<std::size_t>(error)]; }

  void reject(FeedResult error) noexcept { ++feed_rejections_[static_cast<std::size_t>(error)]; }

  bool write_snapshot(std::string_view path) const {
    std::ofstream output{std::string(path)};
    if (!output) {
      return false;
    }
    auto locates = manager_.symbols();
    std::vector<Locate> ordered(locates.begin(), locates.end());
    std::sort(ordered.begin(), ordered.end());
    for (Locate locate : ordered) {
      output << "symbol " << locate << ' ';
      print_symbol(output, *manager_.symbol(locate));
      output << '\n';
      auto snapshot = manager_.book(locate)->snapshot();
      const auto write_side = [&](const auto& orders) {
        for (const auto& order : orders) {
          output << static_cast<char>(order.side) << ' ' << order.price << ' ' << order.id << ' '
                 << order.shares << '\n';
        }
      };
      write_side(snapshot.bids);
      write_side(snapshot.asks);
    }
    output.close();
    return static_cast<bool>(output);
  }

  void print_summary(std::ostream& output, std::chrono::duration<double> elapsed) const {
    output << "{\"messages\":";
    write_message_counts(output, counts_);
    output << ",\"rejections\":{";
    bool first = true;
    print_counts(output, decode_names, decode_rejections_, 1, first);
    print_counts(output, feed_names, feed_rejections_, 2, first);
    print_counts(output, apply_names, manager_.rejections(), 1, first);
    output << ",\"wrong_session\":" << wrong_session_;
    output << "},\"elapsed_seconds\":" << std::setprecision(12) << elapsed.count()
           << ",\"messages_per_second\":" << (elapsed.count() > 0 ? total_ / elapsed.count() : 0)
           << ",\"top\":[";

    auto locates = manager_.symbols();
    std::vector<Locate> busiest(locates.begin(), locates.end());
    const auto end = busiest.begin() + std::min<std::size_t>(5, busiest.size());
    std::partial_sort(busiest.begin(), end, busiest.end(), [&](Locate lhs, Locate rhs) {
      const auto left = manager_.activity(lhs);
      const auto right = manager_.activity(rhs);
      return left == right ? lhs < rhs : left > right;
    });

    for (auto current = busiest.begin(); current != end; ++current) {
      const auto locate = *current;
      if (current != busiest.begin()) {
        output << ',';
      }
      output << "{\"locate\":" << locate << ",\"symbol\":";
      print_symbol(output, *manager_.symbol(locate));
      output << ",\"updates\":" << manager_.activity(locate) << ",\"bid\":";
      print_level(output, manager_.book(locate)->best_bid());
      output << ",\"ask\":";
      print_level(output, manager_.book(locate)->best_ask());
      output << '}';
    }
    output << ']';
  }

 private:
  template <typename Names, typename Counts>
  static void print_counts(std::ostream& output, const Names& names, const Counts& counts,
                           std::size_t start, bool& first) {
    for (std::size_t i = start; i < names.size(); ++i) {
      if (!first) {
        output << ',';
      }
      output << '"' << names[i] << "\":" << counts[i];
      first = false;
    }
  }

  BookManager<> manager_;
  MessageCounts counts_{};
  std::array<std::uint64_t, decode_names.size()> decode_rejections_{};
  std::array<std::uint64_t, feed_names.size()> feed_rejections_{};
  std::uint64_t total_ = 0;
  std::uint64_t wrong_session_ = 0;
};

bool run_file(std::string_view path, Handler& handler) {
  std::ifstream input{std::string(path), std::ios::binary};
  if (!input) {
    handler.reject(FeedResult::io_error);
    return false;
  }

  FeedPacket raw;
  DecodedPacket decoded;
  for (;;) {
    const auto result = read_feed_packet(input, raw);
    if (result == FeedResult::end) {
      return true;
    }
    if (result != FeedResult::ok) {
      handler.reject(result);
      return false;
    }
    const auto error = decode_packet(raw.view(), decoded);
    if (error != DecodeError::none) {
      handler.reject(error);
      continue;
    }
    handler.apply(decoded);
  }
}

struct UdpSummary {
  SequenceTracker tracker;
  std::uint64_t socket_errors = 0;
  std::uint64_t overlap = 0;
  std::uint64_t invalid = 0;
  std::uint64_t capacity = 0;

  void print(std::ostream& output) const {
    const auto gaps = tracker.gaps();
    output << ",\"socket_receive_errors\":" << socket_errors
           << ",\"sequence\":{\"gap_count\":" << gaps.size() << ",\"missed\":" << tracker.missed()
           << ",\"duplicates\":" << tracker.duplicates() << ",\"late\":" << tracker.late_packets()
           << ",\"overlap\":" << overlap << ",\"invalid\":" << invalid
           << ",\"capacity\":" << capacity << ",\"ranges\":[";
    for (std::size_t i = 0; i < gaps.size(); ++i) {
      if (i != 0) {
        output << ',';
      }
      output << "{\"start\":" << gaps[i].start << ",\"length\":" << gaps[i].length << '}';
    }
    output << "]}";
  }
};

bool run_udp(UdpReceiver& receiver, Handler& handler, UdpSummary& summary) noexcept {
  DecodedPacket decoded;
  std::optional<std::array<char, 10>> session;
  std::optional<std::uint64_t> end_sequence;
  for (;;) {
    const auto batch = receiver.receive();
    if (batch.error != 0) {
      if (batch.error == EAGAIN || batch.error == EWOULDBLOCK) {
        // Preserve the summary when an external sender leaves without a final heartbeat.
        return end_sequence.has_value();
      }
      ++summary.socket_errors;
      if (batch.error == EINTR) {
        continue;
      }
      return false;
    }

    for (const auto bytes : batch.packets) {
      PacketHeader header;
      if (const auto error = decode_header(bytes, header); error != DecodeError::none) {
        handler.reject(error);
        continue;
      }
      if (session && *session != header.session) {
        handler.reject_session();
        continue;
      }

      const auto observed = summary.tracker.observe(header.sequence, header.count);
      switch (observed) {
        case SequenceResult::duplicate:
          continue;
        case SequenceResult::overlap:
          ++summary.overlap;
          continue;
        case SequenceResult::invalid:
          ++summary.invalid;
          continue;
        case SequenceResult::capacity:
          ++summary.capacity;
          return false;
        case SequenceResult::accepted:
        case SequenceResult::late:
          break;
      }

      if (const auto error = decode_packet(bytes, decoded); error != DecodeError::none) {
        handler.reject(error);
        continue;
      }
      session = header.session;
      if (header.count == 0 && end_sequence && header.sequence >= *end_sequence) {
        return true;
      }
      handler.apply(decoded);
      for (std::size_t i = 0; i < header.count; ++i) {
        const auto* event = std::get_if<SystemEvent>(&decoded.messages[i]);
        if (event && event->event_code == 'C') {
          end_sequence = header.sequence + header.count;
        }
      }
    }
  }
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value) {
  if (text.empty()) {
    return false;
  }
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc{} && end == text.data() + text.size();
}

struct Options {
  bool udp = false;
  std::string_view input;
  std::string_view snapshot;
  int timeout_ms = 5000;
  int receive_buffer = 1 << 20;
};

bool parse_options(int argc, char** argv, Options& options) {
  if (argc < 3 || argc % 2 == 0) {
    return false;
  }
  const std::string_view method(argv[1]);
  if (method != "--file" && method != "--udp") {
    return false;
  }
  options.udp = method == "--udp";
  options.input = argv[2];
  for (int i = 3; i < argc; i += 2) {
    const std::string_view flag(argv[i]);
    const std::string_view value(argv[i + 1]);
    if (flag == "--snapshot" && !value.empty()) {
      options.snapshot = value;
    } else if (options.udp && flag == "--idle-timeout-ms" &&
               parse_integer(value, options.timeout_ms) && options.timeout_ms > 0) {
      continue;
    } else if (options.udp && flag == "--receive-buffer" &&
               parse_integer(value, options.receive_buffer) && options.receive_buffer > 0) {
      continue;
    } else {
      return false;
    }
  }
  return !options.input.empty();
}

}  // namespace
}  // namespace mdfeed

int main(int argc, char** argv) {
  using namespace mdfeed;
  Options options;
  if (!parse_options(argc, argv, options)) {
    std::cerr << "Usage: mdhandler --file PATH [--snapshot PATH]\n"
                 "       mdhandler --udp IPv4:PORT [--snapshot PATH] "
                 "[--idle-timeout-ms N] [--receive-buffer BYTES]\n";
    return 2;
  }

  Handler handler;
  bool complete;
  if (options.udp) {
    const auto colon = options.input.rfind(':');
    std::uint16_t port;
    if (colon == std::string_view::npos || colon == 0 ||
        !parse_integer(options.input.substr(colon + 1), port)) {
      std::cerr << "Expected an IPv4 address and UDP port\n";
      return 2;
    }
    UdpSummary summary;
    UdpReceiver receiver;
    const auto error = receiver.open(options.input.substr(0, colon), port, options.receive_buffer,
                                     options.timeout_ms);
    if (error != 0) {
      std::cerr << "Could not open UDP receiver, errno " << error << '\n';
      return 1;
    }
    std::cerr << "listening " << receiver.local_port() << '\n';
    const auto start = std::chrono::steady_clock::now();
    complete = run_udp(receiver, handler, summary);
    handler.print_summary(std::cout, std::chrono::steady_clock::now() - start);
    summary.print(std::cout);
  } else {
    const auto start = std::chrono::steady_clock::now();
    complete = run_file(options.input, handler);
    handler.print_summary(std::cout, std::chrono::steady_clock::now() - start);
  }
  std::cout << "}\n";

  if (!options.snapshot.empty() && !handler.write_snapshot(options.snapshot)) {
    std::cerr << "Could not write book snapshot\n";
    return 1;
  }
  return complete ? 0 : 1;
}

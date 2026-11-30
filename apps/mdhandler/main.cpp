#include <algorithm>
#include <array>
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

}  // namespace
}  // namespace mdfeed

int main(int argc, char** argv) {
  using namespace mdfeed;
  if ((argc != 3 && argc != 5) || std::string_view(argv[1]) != "--file" ||
      (argc == 5 && std::string_view(argv[3]) != "--snapshot")) {
    std::cerr << "Usage: mdhandler --file PATH [--snapshot PATH]\n";
    return 2;
  }

  Handler handler;
  const auto start = std::chrono::steady_clock::now();
  const bool complete = run_file(argv[2], handler);
  handler.print_summary(std::cout, std::chrono::steady_clock::now() - start);
  std::cout << "}\n";

  if (argc == 5 && !handler.write_snapshot(argv[4])) {
    std::cerr << "Could not write book snapshot\n";
    return 1;
  }
  return complete ? 0 : 1;
}

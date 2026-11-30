#include "mdfeed/generator.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <numeric>
#include <random>
#include <vector>

#include "mdfeed/feed_file.hpp"
#include "message_size.hpp"

namespace mdfeed {

class PacketWriter {
 public:
  explicit PacketWriter(std::ostream& output) : output_(output) {}

  bool append(const Message& message) {
    const auto size = framed_message_size(message);
    if (used_ + size > max_packet_size && !flush()) {
      return false;
    }
    messages_[header_.count++] = message;
    used_ += size;
    return true;
  }

  bool flush() {
    if (header_.count == 0) {
      return true;
    }
    std::array<std::byte, max_packet_size> bytes;
    const auto count = header_.count;
    const auto size = encode_packet(header_, std::span(messages_).first(count), bytes);
    if (write_feed_packet(output_, std::span(bytes).first(size)) != FeedResult::ok) {
      return false;
    }
    header_.sequence += count;
    header_.count = 0;
    used_ = packet_header_size;
    return true;
  }

 private:
  std::ostream& output_;
  PacketHeader header_{{'S', 'Y', 'N', 'T', 'H', ' ', ' ', ' ', ' ', ' '}, 1, 0};
  std::array<Message, max_packet_messages> messages_;
  std::size_t used_ = packet_header_size;
};

struct LiveOrder {
  OrderId id;
  Side side;
  std::uint32_t shares;
  Price price;
};

struct SymbolFlow {
  Price mid = 1'000'000;
  std::vector<LiveOrder> orders;
  std::map<Price, std::size_t> bids;
  std::map<Price, std::size_t> asks;

  std::map<Price, std::size_t>& levels(Side side) { return side == Side::bid ? bids : asks; }

  void add_level(const LiveOrder& order) { ++levels(order.side)[order.price]; }

  void remove_level(const LiveOrder& order) {
    auto& prices = levels(order.side);
    auto level = prices.find(order.price);
    if (--level->second == 0) {
      prices.erase(level);
    }
  }
};

class FlowGenerator {
 public:
  explicit FlowGenerator(const GenerateOptions& options)
      : random_(options.seed),
        symbols_(options.symbols),
        mix_(options.mix),
        total_weight_(std::accumulate(mix_.begin(), mix_.end(), std::uint64_t{0})) {}

  Message next(Timestamp timestamp) {
    const auto index = random_below(symbols_.size());
    const auto locate = static_cast<Locate>(index + 1);
    auto& symbol = symbols_[index];
    const auto delta = static_cast<std::int64_t>(random_below(3)) - 1;
    symbol.mid = clamp_price(symbol.mid + delta * tick);

    auto action = random_below(total_weight_);
    if (action < mix_[0] || symbol.orders.empty()) {
      const auto side = random_below(2) == 0 ? Side::bid : Side::ask;
      const auto order = new_order(symbol, side);
      symbol.orders.push_back(order);
      symbol.add_level(order);
      return AddOrder{locate, timestamp, order.id, side, order.shares, order.price};
    }

    action -= mix_[0];
    const auto position = random_below(symbol.orders.size());
    auto& order = symbol.orders[position];
    // Favor full removals as the book fills to keep the default mix near equilibrium.
    const auto full = random_below(100) < (symbol.orders.size() >= 32 ? 98 : 65);
    const auto id = order.id;
    if (action < mix_[1]) {
      if (full || order.shares == 1) {
        erase(symbol, position);
        return OrderDelete{locate, timestamp, id};
      }
      const auto shares = static_cast<std::uint32_t>(1 + random_below(order.shares - 1));
      order.shares -= shares;
      return OrderCancel{locate, timestamp, id, shares};
    }

    action -= mix_[1];
    if (action < mix_[2]) {
      const auto shares =
          full ? order.shares : static_cast<std::uint32_t>(1 + random_below(order.shares));
      order.shares -= shares;
      if (order.shares == 0) {
        erase(symbol, position);
      }
      return OrderExecuted{locate, timestamp, id, shares, next_match_id_++};
    }

    const auto replacement = new_order(symbol, order.side);
    symbol.remove_level(order);
    symbol.add_level(replacement);
    order = replacement;
    return OrderReplace{locate,         timestamp,          id,
                        replacement.id, replacement.shares, replacement.price};
  }

 private:
  static constexpr Price tick = 100;
  static constexpr Price min_price = tick;
  static constexpr Price max_price = 100'000'000;

  std::uint64_t random_below(std::uint64_t bound) {
    return std::uniform_int_distribution<std::uint64_t>(0, bound - 1)(random_);
  }

  static Price clamp_price(std::int64_t price) {
    return static_cast<Price>(std::clamp<std::int64_t>(price, min_price, max_price));
  }

  LiveOrder new_order(const SymbolFlow& symbol, Side side) {
    const bool bid = side == Side::bid;
    std::int64_t anchor =
        static_cast<std::int64_t>(symbol.mid) + (bid ? -static_cast<std::int64_t>(tick) : tick);
    const auto& same_side = bid ? symbol.bids : symbol.asks;
    if (!same_side.empty() && random_below(10) != 0) {
      anchor = bid ? same_side.rbegin()->first : same_side.begin()->first;
    }
    const auto offset = (static_cast<std::int64_t>(random_below(7)) - 3) * tick;
    auto price =
        std::clamp<Price>(clamp_price(anchor + offset), min_price + tick, max_price - tick);
    // Leave at least one tick between the bid and the ask.
    if (bid && !symbol.asks.empty()) {
      price = std::min(price, symbol.asks.begin()->first - tick);
    } else if (!bid && !symbol.bids.empty()) {
      price = std::max(price, symbol.bids.rbegin()->first + tick);
    }
    return {next_order_id_++, side, static_cast<std::uint32_t>(1 + random_below(500)), price};
  }

  static void erase(SymbolFlow& symbol, std::size_t position) {
    symbol.remove_level(symbol.orders[position]);
    symbol.orders[position] = symbol.orders.back();
    symbol.orders.pop_back();
  }

  std::mt19937_64 random_;
  std::vector<SymbolFlow> symbols_;
  std::array<unsigned, 4> mix_;
  std::uint64_t total_weight_;
  OrderId next_order_id_ = 1;
  std::uint64_t next_match_id_ = 1;
};

GenerateResult generate_feed(std::ostream& output, const GenerateOptions& options,
                             MessageCounts& counts) {
  constexpr Timestamp session_nanoseconds = 86'400'000'000'000;
  counts = {};
  if (options.symbols == 0 || options.messages >= session_nanoseconds - 1 ||
      std::all_of(options.mix.begin(), options.mix.end(),
                  [](unsigned weight) { return weight == 0; })) {
    return GenerateResult::invalid_options;
  }
  PacketWriter packets(output);
  const auto emit = [&packets, &counts](const Message& message) {
    ++counts[message.index()];
    return packets.append(message);
  };
  if (!emit(SystemEvent{0, 'O'}) || !packets.flush()) {
    return GenerateResult::write_error;
  }
  for (unsigned locate = 1; locate <= options.symbols; ++locate) {
    std::array<char, 8> symbol;
    symbol.fill(' ');
    symbol[0] = 'S';
    std::to_chars(symbol.data() + 1, symbol.data() + symbol.size(), locate);
    if (!emit(SymbolDirectory{static_cast<Locate>(locate), symbol})) {
      return GenerateResult::write_error;
    }
  }
  if (!packets.flush()) {
    return GenerateResult::write_error;
  }

  FlowGenerator flow(options);
  for (Timestamp now = 1; now <= options.messages; ++now) {
    if (!emit(flow.next(now))) {
      return GenerateResult::write_error;
    }
  }
  if (!packets.flush() || !emit(SystemEvent{options.messages + 1, 'C'}) || !packets.flush()) {
    return GenerateResult::write_error;
  }
  return GenerateResult::ok;
}

void write_message_counts(std::ostream& output, const MessageCounts& counts) {
  output << "{";
  for (std::size_t i = 0; i < counts.size(); ++i) {
    if (i != 0) {
      output << ',';
    }
    output << '"' << message_type_codes[i] << "\":" << counts[i];
  }
  output << "}";
}

}  // namespace mdfeed

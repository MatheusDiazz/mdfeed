#include "mdfeed/reference_book.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <list>
#include <map>
#include <memory_resource>
#include <stdexcept>
#include <unordered_map>

namespace mdfeed {

class BookStorage final : public std::pmr::memory_resource {
 public:
  explicit BookStorage(std::size_t capacity) : capacity_(capacity), blocks_(block_count(capacity)) {
    for (auto& block : blocks_) {
      block.next = free_;
      free_ = &block;
    }
  }

  // Reserve hash buckets via the regular allocator during startup. With enough buckets
  // for the configured limit, all later requests are for single container nodes.
  template <typename Index>
  void reserve_index(Index& index, std::size_t capacity) {
    struct StartupAllocation {
      bool& enabled;
      ~StartupAllocation() { enabled = false; }
    };
    StartupAllocation scope{use_startup_allocator_};
    use_startup_allocator_ = true;
    index.reserve(capacity);
  }

  bool has_room() const noexcept { return live_ < capacity_; }
  void add_order() noexcept { ++live_; }
  void remove_orders(std::size_t count) noexcept { live_ -= count; }

 private:
  struct alignas(std::max_align_t) Block {
    std::array<std::byte, 96> storage;
    Block* next;
  };

  static std::size_t block_count(std::size_t capacity) {
    // Each live order needs a list node, an index node, and at most one
    // price level. Replace can temporarily hold one additional level.
    if (capacity > (std::numeric_limits<std::size_t>::max() - 1) / 3) {
      throw std::length_error("book storage capacity is too large");
    }
    return capacity * 3 + 1;
  }

  void* do_allocate(std::size_t bytes, std::size_t alignment) override {
    if (use_startup_allocator_) {
      return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }
    // Both supported compilers use libstdc++ on the supported platform.
    // The hot path has already checked capacity before requesting nodes.
    if (free_ == nullptr || bytes > sizeof(Block::storage) || alignment > alignof(Block)) {
      std::terminate();
    }
    auto* block = free_;
    free_ = block->next;
    return block->storage.data();
  }

  void do_deallocate(void* address, std::size_t bytes, std::size_t alignment) override {
    const auto pointer = reinterpret_cast<std::uintptr_t>(address);
    const auto first = reinterpret_cast<std::uintptr_t>(blocks_.data());
    const auto end = first + blocks_.size() * sizeof(Block);
    if (pointer < first || pointer >= end) {
      std::pmr::new_delete_resource()->deallocate(address, bytes, alignment);
      return;
    }
    static_assert(offsetof(Block, storage) == 0);
    auto* block = &blocks_[(pointer - first) / sizeof(Block)];
    block->next = free_;
    free_ = block;
  }

  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  std::size_t capacity_;
  std::vector<Block> blocks_;
  Block* free_ = nullptr;
  std::size_t live_ = 0;
  bool use_startup_allocator_ = false;
};

std::shared_ptr<BookStorage> make_book_storage(std::size_t max_live_orders) {
  return std::make_shared<BookStorage>(max_live_orders);
}

struct ReferenceBook::State {
  // Keep ID and shares in the queue, and record the stable queue iterator in the index.
  struct Order {
    OrderId id;
    std::uint32_t shares;
  };
  using Queue = std::pmr::list<Order>;
  using Levels = std::pmr::map<Price, Queue>;

  struct Position {
    Side side;
    Levels::iterator level;
    Queue::iterator order;
  };

  using Index = std::pmr::unordered_map<OrderId, Position>;

  State(std::size_t capacity, std::shared_ptr<BookStorage> arena)
      : storage(arena ? std::move(arena) : make_book_storage(capacity)),
        limit(capacity),
        bids(storage.get()),
        asks(storage.get()),
        index(storage.get()) {
    storage->reserve_index(index, limit);
  }
  ~State() { storage->remove_orders(index.size()); }

  Levels& levels(Side side) noexcept { return side == Side::bid ? bids : asks; }

  void erase(Index::iterator entry) noexcept {
    const auto [side, level, order] = entry->second;
    auto& queue = level->second;
    queue.erase(order);
    if (queue.empty()) {
      levels(side).erase(level);
    }
    index.erase(entry);
    storage->remove_orders(1);
  }

  BookResult reduce(OrderId id, std::uint32_t shares) noexcept {
    const auto entry = index.find(id);
    if (entry == index.end()) {
      return BookResult::unknown_order;
    }
    auto& remaining = entry->second.order->shares;
    if (shares == 0 || shares > remaining) {
      return BookResult::invalid_quantity;
    }
    remaining -= shares;
    if (remaining == 0) {
      erase(entry);
    }
    return BookResult::ok;
  }

  static Level summarize(const Levels::value_type& level) noexcept {
    Level result{level.first, 0, level.second.size()};
    for (const auto& order : level.second) {
      result.shares += order.shares;
    }
    return result;
  }

  // Declare storage first so it outlives the containers during destruction.
  std::shared_ptr<BookStorage> storage;
  std::size_t limit;
  Levels bids;
  Levels asks;
  Index index;
};

ReferenceBook::ReferenceBook(std::size_t order_capacity)
    : ReferenceBook(order_capacity, make_book_storage(order_capacity)) {}

ReferenceBook::ReferenceBook(std::size_t order_capacity, std::shared_ptr<BookStorage> storage)
    : state_(std::make_unique<State>(order_capacity, std::move(storage))) {}

ReferenceBook::~ReferenceBook() = default;

BookResult ReferenceBook::add(const AddOrder& message) noexcept {
  auto& state = *state_;
  if (message.shares == 0) {
    return BookResult::invalid_quantity;
  }
  if (state.index.contains(message.order_id)) {
    return BookResult::duplicate_order;
  }
  if (state.index.size() >= state.limit || !state.storage->has_room()) {
    return BookResult::capacity;
  }

  auto level = state.levels(message.side).try_emplace(message.price).first;
  auto& queue = level->second;
  auto order = queue.emplace(queue.end(), message.order_id, message.shares);
  state.index.emplace(message.order_id, State::Position{message.side, level, order});
  state.storage->add_order();
  return BookResult::ok;
}

BookResult ReferenceBook::execute(const OrderExecuted& message) noexcept {
  return state_->reduce(message.order_id, message.executed_shares);
}

BookResult ReferenceBook::cancel(const OrderCancel& message) noexcept {
  return state_->reduce(message.order_id, message.canceled_shares);
}

BookResult ReferenceBook::remove(const OrderDelete& message) noexcept {
  const auto entry = state_->index.find(message.order_id);
  if (entry == state_->index.end()) {
    return BookResult::unknown_order;
  }
  state_->erase(entry);
  return BookResult::ok;
}

BookResult ReferenceBook::replace(const OrderReplace& message) noexcept {
  auto& state = *state_;
  const auto entry = state.index.find(message.orig_order_id);
  if (entry == state.index.end()) {
    return BookResult::unknown_order;
  }
  if (state.index.contains(message.new_order_id)) {
    return BookResult::duplicate_order;
  }
  if (message.shares == 0) {
    return BookResult::invalid_quantity;
  }

  const auto [side, old_level, order] = entry->second;
  auto& levels = state.levels(side);
  const auto new_level = levels.try_emplace(message.price).first;
  auto& old_queue = old_level->second;
  auto& new_queue = new_level->second;
  // Splice keeps the iterator valid and works when both prices are the same.
  new_queue.splice(new_queue.end(), old_queue, order);
  *order = {message.new_order_id, message.shares};
  if (old_queue.empty()) {
    levels.erase(old_level);
  }

  // Change the key without temporarily increasing the number of indexed orders.
  auto node = state.index.extract(entry);
  node.key() = message.new_order_id;
  node.mapped().level = new_level;
  state.index.insert(std::move(node));
  return BookResult::ok;
}

std::optional<Level> ReferenceBook::best_bid() const noexcept {
  if (state_->bids.empty()) {
    return std::nullopt;
  }
  return State::summarize(*state_->bids.rbegin());
}

std::optional<Level> ReferenceBook::best_ask() const noexcept {
  if (state_->asks.empty()) {
    return std::nullopt;
  }
  return State::summarize(*state_->asks.begin());
}

std::vector<Level> ReferenceBook::depth(Side side, std::size_t n) const {
  const auto& levels = state_->levels(side);
  std::vector<Level> result;
  result.reserve(std::min(n, levels.size()));
  auto append = [&](auto begin, auto end) {
    for (; begin != end && result.size() < n; ++begin) {
      result.push_back(State::summarize(*begin));
    }
  };
  if (side == Side::bid) {
    append(levels.rbegin(), levels.rend());
  } else {
    append(levels.begin(), levels.end());
  }
  return result;
}

BookSnapshot ReferenceBook::snapshot() const {
  BookSnapshot result;
  auto append = [](auto begin, auto end, Side side, auto& output) {
    for (; begin != end; ++begin) {
      const auto& [price, queue] = *begin;
      for (const auto& [id, shares] : queue) {
        output.push_back({id, side, price, shares});
      }
    }
  };
  append(state_->bids.rbegin(), state_->bids.rend(), Side::bid, result.bids);
  append(state_->asks.begin(), state_->asks.end(), Side::ask, result.asks);
  return result;
}

}  // namespace mdfeed

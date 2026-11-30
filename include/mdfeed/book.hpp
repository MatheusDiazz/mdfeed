#pragma once

#include <concepts>
#include <cstddef>
#include <optional>
#include <vector>

#include "mdfeed/messages.hpp"

namespace mdfeed {

enum class BookResult { ok, unknown_order, duplicate_order, invalid_quantity, capacity };

struct Level {
  Price price;
  std::uint64_t shares;
  std::size_t order_count;
  bool operator==(const Level&) const = default;
};

struct SnapshotOrder {
  OrderId id;
  Side side;
  Price price;
  std::uint32_t shares;
  bool operator==(const SnapshotOrder&) const = default;
};

struct BookSnapshot {
  // Bids descend by price and asks ascend. Each price level is in FIFO order.
  std::vector<SnapshotOrder> bids;
  std::vector<SnapshotOrder> asks;
  bool operator==(const BookSnapshot&) const = default;
};

template <typename T>
concept Book = requires(T& book, const T& view, const AddOrder& add, const OrderExecuted& execute,
                        const OrderCancel& cancel, const OrderDelete& remove,
                        const OrderReplace& replace, Side side, std::size_t n) {
  { book.add(add) } noexcept -> std::same_as<BookResult>;
  { book.execute(execute) } noexcept -> std::same_as<BookResult>;
  { book.cancel(cancel) } noexcept -> std::same_as<BookResult>;
  { book.remove(remove) } noexcept -> std::same_as<BookResult>;
  { book.replace(replace) } noexcept -> std::same_as<BookResult>;
  { view.best_bid() } noexcept -> std::same_as<std::optional<Level>>;
  { view.best_ask() } noexcept -> std::same_as<std::optional<Level>>;
  { view.depth(side, n) } -> std::same_as<std::vector<Level>>;
  { view.snapshot() } -> std::same_as<BookSnapshot>;
};

}  // namespace mdfeed

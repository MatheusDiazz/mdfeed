#pragma once

#include <memory>

#include "mdfeed/book.hpp"

namespace mdfeed {

class BookStorage;

// The manager shares its startup allocation across books so inactive symbols do not
// each reserve space for their worst-case number of price levels.
std::shared_ptr<BookStorage> make_book_storage(std::size_t max_live_orders);

class ReferenceBook {
 public:
  explicit ReferenceBook(std::size_t order_capacity = 4096);
  ReferenceBook(std::size_t order_capacity, std::shared_ptr<BookStorage> storage);
  ~ReferenceBook();
  ReferenceBook(const ReferenceBook&) = delete;
  ReferenceBook& operator=(const ReferenceBook&) = delete;

  BookResult add(const AddOrder& message) noexcept;
  BookResult execute(const OrderExecuted& message) noexcept;
  BookResult cancel(const OrderCancel& message) noexcept;
  BookResult remove(const OrderDelete& message) noexcept;
  BookResult replace(const OrderReplace& message) noexcept;

  std::optional<Level> best_bid() const noexcept;
  std::optional<Level> best_ask() const noexcept;
  std::vector<Level> depth(Side side, std::size_t n) const;
  BookSnapshot snapshot() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

static_assert(Book<ReferenceBook>);

}  // namespace mdfeed

#pragma once

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <span>

#include "mdfeed/reference_book.hpp"

namespace mdfeed {

enum class ApplyResult {
  ok,
  unknown_locate,
  unknown_order,
  duplicate_order,
  invalid_quantity,
  capacity,
  conflicting_directory,
  count
};

template <Book BookType = ReferenceBook>
class BookManager {
 public:
  using RejectionCounts = std::array<std::uint64_t, static_cast<std::size_t>(ApplyResult::count)>;

  explicit BookManager(std::size_t max_symbols = 256, std::size_t orders_per_book = 4096,
                       std::size_t max_live_orders = 65536)
      : slot_by_locate_(locate_count, unregistered),
        capacity_(std::min(max_symbols, locate_count)),
        slots_(std::make_unique<Slot[]>(capacity_)) {
    locates_.reserve(capacity_);
    if constexpr (std::same_as<BookType, ReferenceBook>) {
      const auto storage = make_book_storage(max_live_orders);
      for (std::size_t i = 0; i < capacity_; ++i) {
        slots_[i].book.emplace(orders_per_book, storage);
      }
    } else {
      for (std::size_t i = 0; i < capacity_; ++i) {
        if constexpr (std::constructible_from<BookType, std::size_t>) {
          slots_[i].book.emplace(orders_per_book);
        } else {
          slots_[i].book.emplace();
        }
      }
    }
  }

  ApplyResult apply(const Message& message) noexcept {
    const auto result =
        std::visit([this](const auto& value) { return this->apply_one(value); }, message);
    if (result != ApplyResult::ok) {
      ++rejections_[static_cast<std::size_t>(result)];
    }
    return result;
  }

  const RejectionCounts& rejections() const noexcept { return rejections_; }

  // Registered locates in directory arrival order.
  std::span<const Locate> symbols() const noexcept { return locates_; }

  const SymbolDirectory* symbol(Locate locate) const noexcept {
    const auto* slot = find_slot(locate);
    return slot == nullptr ? nullptr : &slot->directory;
  }

  const BookType* book(Locate locate) const noexcept {
    const auto* slot = find_slot(locate);
    return slot == nullptr ? nullptr : &*slot->book;
  }

  // Count accepted order messages. Directory and system events carry no order activity.
  std::uint64_t activity(Locate locate) const noexcept {
    const auto* slot = find_slot(locate);
    return slot == nullptr ? 0 : slot->activity;
  }

 private:
  static constexpr std::size_t locate_count =
      static_cast<std::size_t>(std::numeric_limits<Locate>::max()) + 1;
  static constexpr std::size_t unregistered = locate_count;

  struct Slot {
    SymbolDirectory directory{};
    std::optional<BookType> book;
    std::uint64_t activity = 0;
  };

  Slot* find_slot(Locate locate) const noexcept {
    const auto index = slot_by_locate_[locate];
    return index == unregistered ? nullptr : &slots_[index];
  }

  ApplyResult apply_one(const SystemEvent&) noexcept { return ApplyResult::ok; }

  ApplyResult apply_one(const SymbolDirectory& message) noexcept {
    if (const auto* slot = find_slot(message.locate)) {
      return slot->directory == message ? ApplyResult::ok : ApplyResult::conflicting_directory;
    }
    if (locates_.size() == capacity_) {
      return ApplyResult::capacity;
    }

    const auto index = locates_.size();
    slots_[index].directory = message;
    slot_by_locate_[message.locate] = index;
    locates_.push_back(message.locate);
    return ApplyResult::ok;
  }

  template <typename OrderMessage>
  ApplyResult apply_one(const OrderMessage& message) noexcept {
    auto* slot = find_slot(message.locate);
    if (slot == nullptr) {
      return ApplyResult::unknown_locate;
    }
    const auto result = update(*slot->book, message);
    switch (result) {
      case BookResult::ok:
        ++slot->activity;
        return ApplyResult::ok;
      case BookResult::unknown_order:
        return ApplyResult::unknown_order;
      case BookResult::duplicate_order:
        return ApplyResult::duplicate_order;
      case BookResult::invalid_quantity:
        return ApplyResult::invalid_quantity;
      case BookResult::capacity:
        return ApplyResult::capacity;
    }
    std::terminate();
  }

  static BookResult update(BookType& book, const AddOrder& value) noexcept {
    return book.add(value);
  }
  static BookResult update(BookType& book, const OrderExecuted& value) noexcept {
    return book.execute(value);
  }
  static BookResult update(BookType& book, const OrderCancel& value) noexcept {
    return book.cancel(value);
  }
  static BookResult update(BookType& book, const OrderDelete& value) noexcept {
    return book.remove(value);
  }
  static BookResult update(BookType& book, const OrderReplace& value) noexcept {
    return book.replace(value);
  }

  std::vector<std::size_t> slot_by_locate_;
  std::size_t capacity_;
  std::unique_ptr<Slot[]> slots_;
  std::vector<Locate> locates_;
  RejectionCounts rejections_{};
};

}  // namespace mdfeed

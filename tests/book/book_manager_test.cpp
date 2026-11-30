#include "mdfeed/book_manager.hpp"

#include <gtest/gtest.h>

namespace mdfeed {
namespace {

constexpr SymbolDirectory first{10, {'A', 'L', 'P', 'H', 'A', ' ', ' ', ' '}};
constexpr SymbolDirectory second{65535, {'B', 'E', 'T', 'A', ' ', ' ', ' ', ' '}};

TEST(BookManager, RegistersAndRoutesAllMessageTypes) {
  BookManager manager(2, 2, 3);
  ASSERT_EQ(manager.apply(SystemEvent{0, 'O'}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(first), ApplyResult::ok);
  ASSERT_EQ(manager.apply(second), ApplyResult::ok);
  ASSERT_EQ(manager.apply(first), ApplyResult::ok);
  ASSERT_EQ(manager.symbols().size(), 2U);
  EXPECT_EQ(manager.symbols()[0], first.locate);
  EXPECT_EQ(manager.symbols()[1], second.locate);
  ASSERT_NE(manager.symbol(first.locate), nullptr);
  EXPECT_EQ(*manager.symbol(first.locate), first);

  ASSERT_EQ(manager.apply(AddOrder{first.locate, 1, 7, Side::bid, 50, 100}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(AddOrder{second.locate, 2, 9, Side::ask, 60, 103}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(OrderExecuted{first.locate, 3, 7, 20, 0}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(OrderCancel{first.locate, 4, 7, 10}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(OrderReplace{first.locate, 5, 7, 8, 5, 101}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(OrderDelete{second.locate, 6, 9}), ApplyResult::ok);
  ASSERT_EQ(manager.apply(SystemEvent{7, 'C'}), ApplyResult::ok);

  EXPECT_EQ(manager.activity(first.locate), 4U);
  EXPECT_EQ(manager.activity(second.locate), 2U);
  ASSERT_NE(manager.book(first.locate), nullptr);
  ASSERT_NE(manager.book(second.locate), nullptr);
  EXPECT_EQ(manager.book(first.locate)->best_bid(), (Level{101, 5, 1}));
  EXPECT_EQ(manager.book(second.locate)->best_ask(), std::nullopt);
  EXPECT_EQ(manager.rejections(), (BookManager<>::RejectionCounts{}));
}

TEST(BookManager, CountsRejectionsByReasonAndKeepsValidOrders) {
  BookManager manager(1, 1, 1);
  ASSERT_EQ(manager.apply(first), ApplyResult::ok);
  auto conflict = first;
  conflict.symbol[0] = 'X';
  EXPECT_EQ(manager.apply(conflict), ApplyResult::conflicting_directory);
  EXPECT_EQ(manager.apply(second), ApplyResult::capacity);
  EXPECT_EQ(manager.apply(AddOrder{second.locate, 1, 1, Side::bid, 10, 11}),
            ApplyResult::unknown_locate);
  EXPECT_EQ(manager.apply(OrderDelete{second.locate, 2, 1}), ApplyResult::unknown_locate);
  EXPECT_EQ(manager.apply(OrderDelete{first.locate, 3, 1}), ApplyResult::unknown_order);
  ASSERT_EQ(manager.apply(AddOrder{first.locate, 4, 1, Side::bid, 10, 11}), ApplyResult::ok);
  EXPECT_EQ(manager.apply(AddOrder{first.locate, 5, 2, Side::bid, 10, 11}), ApplyResult::capacity);
  EXPECT_EQ(manager.apply(AddOrder{first.locate, 6, 1, Side::ask, 10, 11}),
            ApplyResult::duplicate_order);
  EXPECT_EQ(manager.apply(OrderCancel{first.locate, 7, 1, 11}), ApplyResult::invalid_quantity);

  EXPECT_EQ(manager.rejections(), (BookManager<>::RejectionCounts{0, 2, 1, 1, 1, 2, 1}));
  EXPECT_EQ(manager.activity(first.locate), 1U);
  EXPECT_EQ(manager.activity(second.locate), 0U);
  EXPECT_EQ(manager.book(second.locate), nullptr);
  EXPECT_EQ(manager.symbol(second.locate), nullptr);
  EXPECT_EQ(manager.book(first.locate)->best_bid(), (Level{11, 10, 1}));
  EXPECT_EQ(*manager.symbol(first.locate), first);
}

TEST(BookManager, UsesSameRoutingWithAnotherBookType) {
  struct AlternateBook : ReferenceBook {
    using ReferenceBook::ReferenceBook;
  };
  BookManager<AlternateBook> manager(1, 1);
  ASSERT_EQ(manager.apply(first), ApplyResult::ok);
  ASSERT_EQ(manager.apply(AddOrder{first.locate, 1, 3, Side::bid, 10, 11}), ApplyResult::ok);
  EXPECT_EQ(manager.book(first.locate)->best_bid(), (Level{11, 10, 1}));
}

}  // namespace
}  // namespace mdfeed

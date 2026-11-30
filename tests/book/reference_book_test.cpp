#include "mdfeed/reference_book.hpp"

#include <gtest/gtest.h>

namespace mdfeed {
namespace {

TEST(ReferenceBook, DepthAndSnapshotFollowPriceTimePriority) {
  ReferenceBook book(5);
  EXPECT_EQ(book.best_bid(), std::nullopt);
  EXPECT_EQ(book.best_ask(), std::nullopt);
  ASSERT_EQ(book.add({1, 1, 10, Side::bid, 50, 100}), BookResult::ok);
  ASSERT_EQ(book.add({1, 2, 11, Side::bid, 20, 101}), BookResult::ok);
  ASSERT_EQ(book.add({1, 3, 12, Side::bid, 30, 101}), BookResult::ok);
  ASSERT_EQ(book.add({1, 4, 13, Side::ask, 40, 103}), BookResult::ok);
  ASSERT_EQ(book.add({1, 5, 14, Side::ask, 60, 102}), BookResult::ok);

  EXPECT_EQ(book.best_bid(), (Level{101, 50, 2}));
  EXPECT_EQ(book.best_ask(), (Level{102, 60, 1}));
  EXPECT_EQ(book.depth(Side::bid, 3), (std::vector<Level>{{101, 50, 2}, {100, 50, 1}}));
  EXPECT_EQ(book.depth(Side::ask, 1), (std::vector<Level>{{102, 60, 1}}));
  EXPECT_TRUE(book.depth(Side::ask, 0).empty());
  const BookSnapshot expected{
      {{11, Side::bid, 101, 20}, {12, Side::bid, 101, 30}, {10, Side::bid, 100, 50}},
      {{14, Side::ask, 102, 60}, {13, Side::ask, 103, 40}}};
  EXPECT_EQ(book.snapshot(), expected);
}

TEST(ReferenceBook, PartialExecutionAndCancelPreserveRemainingOrder) {
  ReferenceBook book(2);
  ASSERT_EQ(book.add({1, 1, 1, Side::ask, 100, 500}), BookResult::ok);
  ASSERT_EQ(book.add({1, 2, 2, Side::ask, 10, 500}), BookResult::ok);
  ASSERT_EQ(book.execute({1, 3, 1, 35, 17}), BookResult::ok);
  ASSERT_EQ(book.cancel({1, 4, 1, 15}), BookResult::ok);
  EXPECT_EQ(book.best_ask(), (Level{500, 60, 2}));
  EXPECT_EQ(book.snapshot().asks,
            (std::vector<SnapshotOrder>{{1, Side::ask, 500, 50}, {2, Side::ask, 500, 10}}));

  ASSERT_EQ(book.cancel({1, 5, 1, 50}), BookResult::ok);
  EXPECT_EQ(book.best_ask(), (Level{500, 10, 1}));
  ASSERT_EQ(book.execute({1, 6, 2, 10, 18}), BookResult::ok);
  EXPECT_EQ(book.best_ask(), std::nullopt);
  EXPECT_TRUE(book.snapshot().asks.empty());
}

TEST(ReferenceBook, ReplaceLosesPriorityAtSamePriceAndMovesAcrossLevels) {
  ReferenceBook book(2);
  ASSERT_EQ(book.add({1, 1, 1, Side::bid, 20, 51}), BookResult::ok);
  ASSERT_EQ(book.add({1, 2, 2, Side::bid, 10, 51}), BookResult::ok);
  ASSERT_EQ(book.replace({1, 3, 1, 3, 11, 51}), BookResult::ok);
  EXPECT_EQ(book.snapshot().bids,
            (std::vector<SnapshotOrder>{{2, Side::bid, 51, 10}, {3, Side::bid, 51, 11}}));
  ASSERT_EQ(book.replace({1, 4, 3, 4, 13, 52}), BookResult::ok);
  ASSERT_EQ(book.replace({1, 5, 2, 5, 12, 50}), BookResult::ok);
  EXPECT_EQ(book.depth(Side::bid, 3), (std::vector<Level>{{52, 13, 1}, {50, 12, 1}}));
  ASSERT_EQ(book.remove({1, 6, 4}), BookResult::ok);
  EXPECT_EQ(book.best_bid(), (Level{50, 12, 1}));
}

TEST(ReferenceBook, RejectsInvalidUpdatesWithoutChangingState) {
  ReferenceBook book(1);
  ASSERT_EQ(book.add({1, 1, 1, Side::bid, 10, 51}), BookResult::ok);
  const auto before = book.snapshot();
  EXPECT_EQ(book.add({1, 2, 1, Side::ask, 1, 51}), BookResult::duplicate_order);
  EXPECT_EQ(book.add({1, 2, 2, Side::ask, 0, 51}), BookResult::invalid_quantity);
  EXPECT_EQ(book.add({1, 2, 2, Side::ask, 1, 51}), BookResult::capacity);
  EXPECT_EQ(book.execute({1, 2, 2, 1, 3}), BookResult::unknown_order);
  EXPECT_EQ(book.cancel({1, 2, 1, 11}), BookResult::invalid_quantity);
  EXPECT_EQ(book.cancel({1, 2, 1, 0}), BookResult::invalid_quantity);
  EXPECT_EQ(book.remove({1, 2, 2}), BookResult::unknown_order);
  EXPECT_EQ(book.replace({1, 2, 1, 1, 1, 51}), BookResult::duplicate_order);
  EXPECT_EQ(book.replace({1, 2, 2, 3, 1, 51}), BookResult::unknown_order);
  EXPECT_EQ(book.replace({1, 2, 1, 3, 0, 51}), BookResult::invalid_quantity);
  EXPECT_EQ(book.snapshot(), before);
}

TEST(ReferenceBook, SharedCapacityIsRecycledAcrossBooks) {
  const auto storage = make_book_storage(1);
  ReferenceBook first(1, storage);
  ReferenceBook second(1, storage);
  ASSERT_EQ(first.add({1, 1, 1, Side::bid, 10, 51}), BookResult::ok);
  EXPECT_EQ(second.add({2, 2, 2, Side::ask, 10, 52}), BookResult::capacity);
  ASSERT_EQ(first.replace({1, 2, 1, 2, 12, 49}), BookResult::ok);
  ASSERT_EQ(first.remove({1, 3, 2}), BookResult::ok);
  EXPECT_EQ(second.add({2, 4, 3, Side::ask, 10, 52}), BookResult::ok);
}

}  // namespace
}  // namespace mdfeed

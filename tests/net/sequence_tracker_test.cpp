#include "mdfeed/sequence_tracker.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace mdfeed {
namespace {

std::vector<SequenceGap> copy_gaps(const SequenceTracker& tracker) {
  return {tracker.gaps().begin(), tracker.gaps().end()};
}

TEST(SequenceTracker, InOrderPacketsAndHeartbeats) {
  SequenceTracker tracker;
  EXPECT_EQ(tracker.observe(1, 3), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(4, 0), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(2, 0), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(4, 2), SequenceResult::accepted);
  EXPECT_EQ(tracker.next_expected(), 6U);
  EXPECT_TRUE(tracker.gaps().empty());
  EXPECT_EQ(tracker.duplicates(), 0U);
  EXPECT_EQ(tracker.late_packets(), 0U);
}

TEST(SequenceTracker, DuplicateAndOverlapAreRejected) {
  SequenceTracker tracker;
  EXPECT_EQ(tracker.observe(1, 3), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(8, 3), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(1, 3), SequenceResult::duplicate);
  EXPECT_EQ(tracker.observe(8, 3), SequenceResult::duplicate);
  EXPECT_EQ(tracker.observe(3, 3), SequenceResult::overlap);
  EXPECT_EQ(tracker.observe(7, 3), SequenceResult::overlap);
  EXPECT_EQ(tracker.observe(10, 3), SequenceResult::overlap);
  EXPECT_EQ(tracker.duplicates(), 2U);
  EXPECT_EQ(tracker.missed(), 4U);
  EXPECT_EQ(tracker.next_expected(), 11U);
}

TEST(SequenceTracker, FillingTheMiddleSplitsAndEdgeFillsShrink) {
  SequenceTracker tracker;
  EXPECT_EQ(tracker.observe(11, 2), SequenceResult::accepted);
  EXPECT_EQ(tracker.missed(), 10U);
  EXPECT_EQ(tracker.observe(5, 2), SequenceResult::late);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{1, 4}, {7, 4}}));
  EXPECT_EQ(tracker.observe(9, 2), SequenceResult::late);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{1, 4}, {7, 2}}));
  EXPECT_EQ(tracker.observe(1, 2), SequenceResult::late);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{3, 2}, {7, 2}}));
  EXPECT_EQ(tracker.observe(3, 2), SequenceResult::late);
  EXPECT_EQ(tracker.observe(7, 2), SequenceResult::late);
  EXPECT_EQ(tracker.observe(7, 2), SequenceResult::duplicate);
  EXPECT_TRUE(tracker.gaps().empty());
  EXPECT_EQ(tracker.missed(), 0U);
  EXPECT_EQ(tracker.late_packets(), 5U);
  EXPECT_EQ(tracker.next_expected(), 13U);
}

TEST(SequenceTracker, HeartbeatsExposeTrailingLossAndMergeAdjacentGaps) {
  SequenceTracker tracker{20};
  EXPECT_EQ(tracker.observe(25, 0), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(27, 0), SequenceResult::accepted);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{20, 7}}));
  EXPECT_EQ(tracker.observe(25, 4), SequenceResult::late);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{20, 5}}));
  EXPECT_EQ(tracker.next_expected(), 29U);
  EXPECT_EQ(tracker.missed(), 5U);
}

TEST(SequenceTracker, RejectsOverflowAndCapacityWithoutLosingState) {
  SequenceTracker tracker{1, 1};
  EXPECT_EQ(tracker.observe(10, 2), SequenceResult::accepted);
  EXPECT_EQ(tracker.observe(20, 2), SequenceResult::capacity);
  EXPECT_EQ(tracker.observe(5, 2), SequenceResult::capacity);
  EXPECT_EQ(tracker.observe(std::numeric_limits<std::uint64_t>::max(), 1), SequenceResult::invalid);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{1, 9}}));
  EXPECT_EQ(tracker.missed(), 9U);
  EXPECT_EQ(tracker.next_expected(), 12U);
  EXPECT_EQ(tracker.observe(1, 9), SequenceResult::late);
  EXPECT_EQ(tracker.observe(20, 2), SequenceResult::accepted);
  EXPECT_EQ(copy_gaps(tracker), (std::vector<SequenceGap>{{12, 8}}));
}

}  // namespace
}  // namespace mdfeed

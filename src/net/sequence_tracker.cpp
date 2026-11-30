#include "mdfeed/sequence_tracker.hpp"

#include <algorithm>
#include <limits>

namespace mdfeed {
namespace {

std::uint64_t gap_end(const SequenceGap& gap) noexcept { return gap.start + gap.length; }

}  // namespace

SequenceTracker::SequenceTracker(std::uint64_t expected, std::size_t max_gaps)
    : expected_(expected) {
  gaps_.reserve(max_gaps);
}

bool SequenceTracker::append_gap(std::uint64_t end) noexcept {
  const auto length = end - expected_;
  if (!gaps_.empty() && gap_end(gaps_.back()) == expected_) {
    gaps_.back().length += length;
  } else {
    if (gaps_.size() == gaps_.capacity()) {
      return false;
    }
    gaps_.push_back({expected_, length});
  }
  missed_ += length;
  return true;
}

SequenceResult SequenceTracker::observe(std::uint64_t sequence, std::uint16_t count) noexcept {
  if (sequence > std::numeric_limits<std::uint64_t>::max() - count) {
    return SequenceResult::invalid;
  }
  const auto end = sequence + count;
  if (sequence >= expected_) {
    if (sequence > expected_ && !append_gap(sequence)) {
      return SequenceResult::capacity;
    }
    expected_ = end;
    return SequenceResult::accepted;
  }
  // Repeated or stale heartbeats do not carry messages and cannot be late data.
  if (count == 0) {
    return SequenceResult::accepted;
  }

  auto gap = std::lower_bound(
      gaps_.begin(), gaps_.end(), sequence,
      [](const SequenceGap& entry, std::uint64_t start) { return gap_end(entry) <= start; });
  if (gap == gaps_.end() || gap->start >= end) {
    if (end > expected_) {
      return SequenceResult::overlap;
    }
    ++duplicates_;
    return SequenceResult::duplicate;
  }

  const auto old_end = gap_end(*gap);
  // An overlapping datagram cannot be applied as a unit without applying some messages twice.
  if (sequence < gap->start || (end > old_end && old_end != expected_)) {
    return SequenceResult::overlap;
  }
  if (sequence > gap->start && end < old_end) {
    if (gaps_.size() == gaps_.capacity()) {
      return SequenceResult::capacity;
    }
    gap->length = sequence - gap->start;
    gaps_.insert(gap + 1, {end, old_end - end});
  } else if (sequence > gap->start) {
    gap->length = sequence - gap->start;
  } else if (end < old_end) {
    *gap = {end, old_end - end};
  } else {
    gaps_.erase(gap);
  }
  missed_ -= std::min(end, old_end) - sequence;
  expected_ = std::max(expected_, end);
  ++late_packets_;
  return SequenceResult::late;
}

}  // namespace mdfeed

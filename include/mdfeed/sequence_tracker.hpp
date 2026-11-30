#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace mdfeed {

struct SequenceGap {
  std::uint64_t start;
  std::uint64_t length;
  bool operator==(const SequenceGap&) const = default;
};

enum class SequenceResult { accepted, late, duplicate, overlap, invalid, capacity };

class SequenceTracker {
 public:
  // The start is known from the session convention, so initial losses can be reported.
  explicit SequenceTracker(std::uint64_t expected = 1, std::size_t max_gaps = 65536);
  SequenceResult observe(std::uint64_t sequence, std::uint16_t count) noexcept;

  std::uint64_t next_expected() const noexcept { return expected_; }
  std::uint64_t duplicates() const noexcept { return duplicates_; }
  std::uint64_t late_packets() const noexcept { return late_packets_; }
  std::uint64_t missed() const noexcept { return missed_; }
  std::span<const SequenceGap> gaps() const noexcept { return gaps_; }

 private:
  bool append_gap(std::uint64_t end) noexcept;

  std::vector<SequenceGap> gaps_;
  std::uint64_t expected_;
  std::uint64_t duplicates_ = 0;
  std::uint64_t late_packets_ = 0;
  std::uint64_t missed_ = 0;
};

}  // namespace mdfeed

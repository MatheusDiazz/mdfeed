#pragma once

#include <ostream>

#include "mdfeed/messages.hpp"

namespace mdfeed {

struct GenerateOptions {
  Locate symbols = 8;
  std::uint64_t messages =
      10'000;  // Order-flow messages, excluding session and directory messages.
  std::uint64_t seed = 1;
  // Relative weights for adds, cancels/deletes, executions, and replaces.
  std::array<unsigned, 4> mix{45, 40, 10, 5};
};

inline constexpr std::array message_type_codes{'S', 'R', 'A', 'E', 'X', 'D', 'U'};
using MessageCounts = std::array<std::uint64_t, message_type_codes.size()>;
enum class GenerateResult { ok, invalid_options, write_error };

// Writes a complete MiniITCH session and returns counts in message_type_codes order.
GenerateResult generate_feed(std::ostream& output, const GenerateOptions& options,
                             MessageCounts& counts);
void write_message_counts(std::ostream& output, const MessageCounts& counts);

}  // namespace mdfeed

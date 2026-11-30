#pragma once

#include <cstdint>

namespace mdfeed {

// Prices use integer units of one ten-thousandth of a dollar.
using Price = std::uint32_t;
using OrderId = std::uint64_t;
using Locate = std::uint16_t;
// Nanoseconds since midnight in the session.
using Timestamp = std::uint64_t;
enum class Side : char { bid = 'B', ask = 'S' };

}  // namespace mdfeed

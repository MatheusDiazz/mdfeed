#pragma once

#include "mdfeed/messages.hpp"

namespace mdfeed {

// Size of the message length prefix and payload together.
std::size_t framed_message_size(const Message& message) noexcept;

}  // namespace mdfeed

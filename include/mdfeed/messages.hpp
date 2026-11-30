#pragma once

#include <array>
#include <variant>

#include "mdfeed/types.hpp"

namespace mdfeed {

enum class MessageType : char {
  system = 'S',
  directory = 'R',
  add = 'A',
  execute = 'E',
  cancel = 'X',
  remove = 'D',
  replace = 'U'
};

struct SystemEvent {
  Timestamp timestamp;
  char event_code;
  bool operator==(const SystemEvent&) const = default;
};

struct SymbolDirectory {
  Locate locate;
  std::array<char, 8> symbol;  // Space-padded, with no terminator.
  bool operator==(const SymbolDirectory&) const = default;
};

struct AddOrder {
  Locate locate;
  Timestamp timestamp;
  OrderId order_id;
  Side side;
  std::uint32_t shares;
  Price price;
  bool operator==(const AddOrder&) const = default;
};

struct OrderExecuted {
  Locate locate;
  Timestamp timestamp;
  OrderId order_id;
  std::uint32_t executed_shares;
  std::uint64_t match_id;
  bool operator==(const OrderExecuted&) const = default;
};

struct OrderCancel {
  Locate locate;
  Timestamp timestamp;
  OrderId order_id;
  std::uint32_t canceled_shares;
  bool operator==(const OrderCancel&) const = default;
};

struct OrderDelete {
  Locate locate;
  Timestamp timestamp;
  OrderId order_id;
  bool operator==(const OrderDelete&) const = default;
};

struct OrderReplace {
  Locate locate;
  Timestamp timestamp;
  OrderId orig_order_id;
  OrderId new_order_id;
  std::uint32_t shares;
  Price price;
  bool operator==(const OrderReplace&) const = default;
};

using Message = std::variant<SystemEvent, SymbolDirectory, AddOrder, OrderExecuted, OrderCancel,
                             OrderDelete, OrderReplace>;

}  // namespace mdfeed

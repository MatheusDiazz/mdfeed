#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "mdfeed/types.hpp"

namespace mdfeed {

// Callers bound the span before constructing a cursor. Each field is assembled
// byte by byte because wire fields need not have native alignment.
class WireReader {
 public:
  explicit WireReader(const std::byte* cursor) noexcept : cursor_(cursor) {}

  template <std::unsigned_integral UInt>
  void field(UInt& value) noexcept {
    std::uint64_t result = 0;
    for (std::size_t i = 0; i < sizeof(UInt); ++i) {
      result = (result << 8) | std::to_integer<std::uint64_t>(*cursor_++);
    }
    value = static_cast<UInt>(result);
  }

  void field(char& value) noexcept { value = std::to_integer<char>(*cursor_++); }

  void field(Side& value) noexcept {
    char side;
    field(side);
    value = static_cast<Side>(side);
  }

  template <std::size_t N>
  void field(std::array<char, N>& value) noexcept {
    for (char& byte : value) {
      field(byte);
    }
  }

 private:
  const std::byte* cursor_;
};

class WireWriter {
 public:
  explicit WireWriter(std::byte* cursor) noexcept : cursor_(cursor) {}

  template <std::unsigned_integral UInt>
  void field(UInt value) noexcept {
    for (std::size_t i = sizeof(UInt); i > 0; --i) {
      *cursor_++ = static_cast<std::byte>((value >> ((i - 1) * 8)) & 0xff);
    }
  }

  void field(char value) noexcept { *cursor_++ = static_cast<std::byte>(value); }
  void field(Side value) noexcept { field(static_cast<char>(value)); }

  template <std::size_t N>
  void field(const std::array<char, N>& value) noexcept {
    for (char byte : value) {
      field(byte);
    }
  }

 private:
  std::byte* cursor_;
};

}  // namespace mdfeed

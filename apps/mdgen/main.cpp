#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string_view>

#include "mdfeed/generator.hpp"

namespace mdfeed {

struct CommandLine {
  GenerateOptions generate;
  std::filesystem::path output;
  std::filesystem::path summary;
};

static void usage(std::ostream& output) {
  output << "Usage: mdgen --output FILE [--summary FILE] [--symbols N] [--messages N]\n"
            "             [--seed N] [--mix ADD,CANCEL_DELETE,EXECUTE,REPLACE]\n"
            "The message count specifies order flow, plus an open, directory, and close.\n"
            "The JSON summary defaults to FILE.json.\n";
}

template <typename UInt>
static bool parse_unsigned(std::string_view text, UInt& value) {
  const auto* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

static bool parse_mix(std::string_view text, std::array<unsigned, 4>& mix) {
  for (std::size_t i = 0; i < mix.size(); ++i) {
    const auto comma = text.find(',');
    const bool last = i + 1 == mix.size();
    if ((comma == text.npos) != last || !parse_unsigned(text.substr(0, comma), mix[i])) {
      return false;
    }
    if (!last) {
      text.remove_prefix(comma + 1);
    }
  }
  return true;
}

static bool parse_command_line(std::span<char*> args, CommandLine& options) {
  if (args.size() % 2 != 0) {
    return false;
  }
  for (std::size_t i = 0; i < args.size(); i += 2) {
    const std::string_view option = args[i];
    const std::string_view value = args[i + 1];
    if (option == "--output") {
      options.output = value;
    } else if (option == "--summary") {
      options.summary = value;
    } else if (option == "--symbols") {
      if (!parse_unsigned(value, options.generate.symbols)) {
        return false;
      }
    } else if (option == "--messages") {
      if (!parse_unsigned(value, options.generate.messages)) {
        return false;
      }
    } else if (option == "--seed") {
      if (!parse_unsigned(value, options.generate.seed)) {
        return false;
      }
    } else if (option == "--mix") {
      if (!parse_mix(value, options.generate.mix)) {
        return false;
      }
    } else {
      return false;
    }
  }
  if (options.summary.empty()) {
    options.summary = options.output;
    options.summary += ".json";
  }
  return !options.output.empty();
}

static bool same_file(const std::filesystem::path& left, const std::filesystem::path& right) {
  const auto left_path = std::filesystem::weakly_canonical(left);
  const auto right_path = std::filesystem::weakly_canonical(right);
  std::error_code error;
  return left_path == right_path || std::filesystem::equivalent(left_path, right_path, error);
}

static int run(const CommandLine& options) {
  if (same_file(options.output, options.summary)) {
    std::cerr << "Feed and summary require separate files.\n";
    return 1;
  }
  std::ofstream output(options.output, std::ios::binary);
  if (!output) {
    std::cerr << "Cannot open feed output " << options.output << '\n';
    return 1;
  }
  MessageCounts counts{};
  const auto result = generate_feed(output, options.generate, counts);
  output.close();
  if (result != GenerateResult::ok || !output) {
    std::cerr << (result == GenerateResult::invalid_options ? "Invalid generator options.\n"
                                                            : "Could not write the feed.\n");
    return 1;
  }

  std::ofstream summary(options.summary);
  write_message_counts(summary, counts);
  summary << '\n';
  summary.close();
  if (!summary) {
    std::cerr << "Could not write summary " << options.summary << '\n';
    return 1;
  }
  return 0;
}

}  // namespace mdfeed

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    mdfeed::usage(std::cout);
    return 0;
  }
  mdfeed::CommandLine options;
  if (!mdfeed::parse_command_line(std::span(argv + 1, static_cast<std::size_t>(argc - 1)),
                                  options)) {
    mdfeed::usage(std::cerr);
    return 1;
  }
  try {
    return mdfeed::run(options);
  } catch (const std::exception& error) {
    std::cerr << "mdgen: " << error.what() << '\n';
    return 1;
  }
}

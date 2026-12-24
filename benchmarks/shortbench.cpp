// This benchmnark program seeks to measure the performance of very short
// functions calls to various simdutf functions.
// You can process the result with the script at scripts/shortinputplots.py
// to generate plots. See the instructions in that script for more details.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "simdutf.h"

#include "event_counter.h"

struct BenchmarkFunc {
  std::string name;
  std::function<std::function<size_t()>(std::span<const char>, std::span<char>)>
      maker;
};

// Benchmarked functions.
std::vector<BenchmarkFunc> available_functions = {
    {"validate_ascii",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         return simdutf::validate_ascii(input.data(), input.size());
       };
     }},
    {"validate_utf8",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         return simdutf::validate_utf8(input.data(), input.size());
       };
     }},
    {"utf8_length_from_latin1",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len =
             simdutf::utf8_length_from_latin1(input.data(), input.size());
         return len;
       };
     }},
    {"utf16_length_from_utf8",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len =
             simdutf::utf16_length_from_utf8(input.data(), input.size());
         return len;
       };
     }},
    {"utf32_length_from_utf8",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len =
             simdutf::utf32_length_from_utf8(input.data(), input.size());
         return len;
       };
     }},
    {"count_utf8",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t count = simdutf::count_utf8(input.data(), input.size());
         return count;
       };
     }},
    {"count_utf16",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t count = simdutf::count_utf16(
             reinterpret_cast<const char16_t *>(input.data()),
             input.size() / 2);
         return count;
       };
     }},
    {"utf8_length_from_utf16",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len = simdutf::utf8_length_from_utf16(
             reinterpret_cast<const char16_t *>(input.data()),
             input.size() / 2);
         return len;
       };
     }},
    {"utf16_length_from_utf32",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len = simdutf::utf16_length_from_utf32(
             reinterpret_cast<const char32_t *>(input.data()),
             input.size() / 4);
         return len;
       };
     }},
    {"utf32_length_from_utf16",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len = simdutf::utf32_length_from_utf16(
             reinterpret_cast<const char16_t *>(input.data()),
             input.size() / 2);
         return len;
       };
     }},
    {"utf8_length_from_utf32",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         size_t len = simdutf::utf8_length_from_utf32(
             reinterpret_cast<const char32_t *>(input.data()),
             input.size() / 4);
         return len;
       };
     }},
    {"convert_latin1_to_utf8",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_latin1_to_utf8(
             input.data(), input.size(), output.data());
         return len;
       };
     }},
    {"convert_latin1_to_utf16le",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_latin1_to_utf16le(
             input.data(), input.size(),
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"convert_latin1_to_utf16be",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_latin1_to_utf16be(
             input.data(), input.size(),
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"convert_latin1_to_utf32",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_latin1_to_utf32(
             input.data(), input.size(),
             reinterpret_cast<char32_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf8_to_latin1",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf8_to_latin1(
             input.data(), input.size(), output.data());
         return len;
       };
     }},
    {"convert_utf8_to_utf16le",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf8_to_utf16le(
             input.data(), input.size(),
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf8_to_utf16be",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf8_to_utf16be(
             input.data(), input.size(),
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf8_to_utf32",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf8_to_utf32(
             input.data(), input.size(),
             reinterpret_cast<char32_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf16le_to_latin1",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16le_to_latin1(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             output.data());
         return len;
       };
     }},
    {"convert_utf16le_to_utf8",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16le_to_utf8(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             output.data());
         return len;
       };
     }},
    {"convert_utf16le_to_utf32",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16le_to_utf32(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             reinterpret_cast<char32_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf16be_to_latin1",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16be_to_latin1(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             output.data());
         return len;
       };
     }},
    {"convert_utf16be_to_utf8",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16be_to_utf8(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             output.data());
         return len;
       };
     }},
    {"convert_utf16be_to_utf32",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf16be_to_utf32(
             reinterpret_cast<const char16_t *>(input.data()), input.size() / 2,
             reinterpret_cast<char32_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf32_to_latin1",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf32_to_latin1(
             reinterpret_cast<const char32_t *>(input.data()), input.size() / 4,
             output.data());
         return len;
       };
     }},
    {"convert_utf32_to_utf8",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf32_to_utf8(
             reinterpret_cast<const char32_t *>(input.data()), input.size() / 4,
             output.data());
         return len;
       };
     }},
    {"convert_utf32_to_utf16le",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf32_to_utf16le(
             reinterpret_cast<const char32_t *>(input.data()), input.size() / 4,
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"convert_utf32_to_utf16be",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::convert_utf32_to_utf16be(
             reinterpret_cast<const char32_t *>(input.data()), input.size() / 4,
             reinterpret_cast<char16_t *>(output.data()));
         return len;
       };
     }},
    {"binary_to_base64",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         size_t len = simdutf::binary_to_base64(input.data(), input.size(),
                                                output.data());
         return len;
       };
     }},
    {"base64_to_binary",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         auto result = simdutf::base64_to_binary(input.data(), input.size(),
                                                 output.data());
         return result.count;
       };
     }},
    {"base64_to_binary_safe",
     [](std::span<const char> input, std::span<char> output) {
       return [input, output]() -> size_t {
         auto result = simdutf::base64_to_binary_safe(input, output);
         return std::get<1>(result);
       };
     }},
    {"find_equal",
     [](std::span<const char> input, [[maybe_unused]] std::span<char> output) {
       return [input]() -> size_t {
         auto it =
             simdutf::find(input.data(), input.data() + input.size(), '=');
         return it - input.data();
       };
     }},
};

struct time_stats {
  double m_instructions;
  double m_cycles;
  double m_nanoseconds;
  double m_error; // relative error estimate
  double elapsed_ns() const { return m_nanoseconds; }
  double cycles() const { return m_cycles; }
  double instructions() const { return m_instructions; }
  double error() const { return m_error; }
};

event_collector collector;

// We expect the functions to be really short, so we do not want too much
// overhead. Thus we benchmark with multiple inner repeats.
template <class function_type>
time_stats bench(const function_type &function, size_t min_inner_repeat = 1000,
                 size_t min_repeat = 10, size_t min_time_ns = 1000000000,
                 size_t max_repeat = 1000000) {
  event_aggregate aggregate{};
  size_t N = min_repeat;
  if (N == 0) {
    N = 1;
  }
  volatile size_t dummy = 0; // to prevent optimizing away the loop
  for (size_t i = 0; i < N; i++) {
    std::atomic_thread_fence(std::memory_order_acquire);
    collector.start();
    size_t accumulator = 0;
    for (size_t j = 0; j < min_inner_repeat; j++) {
      accumulator += function();
    }
    std::atomic_thread_fence(std::memory_order_release);
    event_count allocate_count = collector.end();
    dummy += accumulator;
    aggregate << allocate_count;
    if ((i + 1 == N) && (aggregate.total_elapsed_ns() < min_time_ns) &&
        (N < max_repeat)) {
      N *= 10;
    }
  }
  // As an estimate of the timing error, we report the difference between the
  // average run and the best run. Note that distributions are expected to be
  // *log-normal*, and not normal, so this is a good measure of variability.
  double error = (aggregate.elapsed_ns() - aggregate.best.elapsed_ns()) /
                 aggregate.worst.elapsed_ns();
  return time_stats{aggregate.instructions() / min_inner_repeat,
                    aggregate.cycles() / min_inner_repeat,
                    aggregate.elapsed_ns() / min_inner_repeat, error};
}

std::vector<char> read_file(const char *filename) {
  std::ifstream file;
  file.exceptions(std::ifstream::failbit | std::ifstream::badbit);
  file.open(filename);
  std::vector<char> input_data;
  input_data.assign(std::istreambuf_iterator<char>(file),
                    std::istreambuf_iterator<char>());
  return input_data;
}

void print_table_header(bool has_events) {
  if (has_events) {
    printf("%-10s %-18s %-18s %6s %-15s %-15s %-15s\n", "Size",
           "Total Time (ns)", "Time/Byte (ns)", "Err%", "Cycles/Byte",
           "Ins/Byte", "Ins/Cycle");
    printf("-------------------------------------------------------------------"
           "---------------------------------------------\n");
  } else {
    printf("%-10s %-18s %-18s %6s\n", "Size", "Total Time (ns)",
           "Time/Byte (ns)", "Err%");
    printf("---------------------------------------------------------------\n");
  }
}

void print_table_row(size_t size, time_stats stats, bool has_events) {
  double total_ns = stats.elapsed_ns();
  double time_per_byte_ns = (size == 0) ? 0.0 : total_ns / (double)size;
  int error_pct = int(std::lround(stats.error() * 100.0));
  if (error_pct < 0)
    error_pct = 0;
  if (error_pct > 100)
    error_pct = 100;

  if (has_events) {
    double cycles_per_byte = (size == 0) ? 0.0 : stats.cycles() / (double)size;
    double Ins_per_byte =
        (size == 0) ? 0.0 : stats.instructions() / (double)size;
    double Ins_per_cycle = (stats.cycles() == 0)
                               ? 0.0
                               : stats.instructions() / (double)stats.cycles();
    printf("%-10zu %-18.1f   %-15.1f   %5d  %-15.1f %-15.1f   %-15.1f\n", size,
           total_ns, time_per_byte_ns, error_pct, cycles_per_byte, Ins_per_byte,
           Ins_per_cycle);
  } else {
    printf("%-10zu %-18.1f   %-15.1f   %5d\n", size, total_ns, time_per_byte_ns,
           error_pct);
  }
}

bool takes_utf8(const std::string &name) {
  return name.rfind("validate_utf8", 0) == 0 ||
         name.rfind("convert_utf8", 0) == 0 ||
         name.rfind("count_utf8", 0) == 0 ||
         name.find("_from_utf8") != std::string::npos;
}

size_t input_unit(const std::string &name) {
  for (const auto &[encoding, unit] :
       {std::pair<std::string, size_t>{"utf16", sizeof(char16_t)},
        std::pair<std::string, size_t>{"utf32", sizeof(char32_t)}}) {
    if (name.rfind("convert_" + encoding, 0) == 0 ||
        name.rfind("count_" + encoding, 0) == 0 ||
        name.find("_from_" + encoding) != std::string::npos) {
      return unit;
    }
  }
  return 1;
}

bool is_continuation(char c) { return (uint8_t(c) & 0xc0) == 0x80; }

// Slices drawn among those that start and end at characters, for the inputs
// where random positions rarely give one.
std::vector<std::span<const char>>
random_utf8_slices(const std::vector<char> &data, size_t min_size,
                   size_t max_size, size_t count, std::mt19937 &gen) {
  std::vector<size_t> bounds;
  for (size_t i = 0; i < data.size(); i++) {
    if (!is_continuation(data[i])) {
      bounds.push_back(i);
    }
  }
  bounds.push_back(data.size());
  struct candidate {
    size_t start, first_end, last_end;
  };
  std::vector<candidate> candidates;
  for (size_t i = 0, first = 0, last = 0; i < bounds.size(); i++) {
    while (first < bounds.size() && bounds[first] < bounds[i] + min_size) {
      first++;
    }
    while (last < bounds.size() && bounds[last] <= bounds[i] + max_size) {
      last++;
    }
    if (first < last) {
      candidates.push_back({bounds[i], first, last - 1});
    }
  }
  std::vector<std::span<const char>> slices;
  while (!candidates.empty() && slices.size() < count) {
    const candidate &c = candidates[std::uniform_int_distribution<size_t>(
        0, candidates.size() - 1)(gen)];
    const size_t end = bounds[std::uniform_int_distribution<size_t>(
        c.first_end, c.last_end)(gen)];
    slices.emplace_back(data.data() + c.start, end - c.start);
  }
  return slices;
}

std::vector<std::span<const char>>
random_slices(const std::vector<char> &data, size_t min_size, size_t max_size,
              size_t count, uint32_t seed, size_t unit, bool utf8) {
  constexpr size_t max_attempts = 10000;
  const size_t min_units = (min_size + unit - 1) / unit;
  const size_t max_units = max_size / unit;
  if (max_units == 0 || min_units > max_units) {
    return {};
  }
  std::mt19937 gen(seed);
  std::uniform_int_distribution<size_t> size_dist(min_units, max_units);
  std::vector<std::span<const char>> slices;
  size_t attempts = 0;
  while (slices.size() < count) {
    const size_t size = size_dist(gen) * unit;
    size_t start =
        std::uniform_int_distribution<size_t>(0, data.size() - size)(gen);
    size_t end = start + size;
    if (utf8) {
      while (start > 0 && start < data.size() && is_continuation(data[start])) {
        start--;
      }
      end = start + size;
      while (end > start && end < data.size() && is_continuation(data[end])) {
        end--;
      }
      if (end - start < min_size) {
        end = start + size;
        while (end < data.size() && is_continuation(data[end])) {
          end++;
        }
      }
      if (end - start < min_size || end - start > max_size) {
        if (++attempts == max_attempts) {
          return random_utf8_slices(data, min_size, max_size, count, gen);
        }
        continue;
      }
      attempts = 0;
    } else {
      start &= ~size_t(3);
      end = start + size;
    }
    slices.emplace_back(data.data() + start, end - start);
  }
  return slices;
}

bool bench_random(const BenchmarkFunc &func, const std::vector<char> &data,
                  std::vector<char> &output, size_t min_size, size_t max_size,
                  size_t count, uint32_t seed, bool has_events) {
  const auto slices =
      random_slices(data, min_size, max_size, count, seed,
                    input_unit(func.name), takes_utf8(func.name));
  if (slices.empty()) {
    std::cerr << func.name << ": found no input of " << min_size << " to "
              << max_size << " bytes" << std::endl;
    return false;
  }
  std::vector<std::function<size_t()>> calls;
  for (const auto &slice : slices) {
    calls.push_back(
        func.maker(slice, std::span<char>(output.data(), output.size())));
  }
  size_t next = 0;
  auto cycling = [&calls, &next]() -> size_t {
    const size_t r = calls[next]();
    next = next + 1 == calls.size() ? 0 : next + 1;
    return r;
  };
  time_stats stats = bench(cycling, calls.size());
  if (has_events) {
    printf("%-26s %zu-%zu bytes, %zu inputs, seed %u: %.1f ns/call, %.1f "
           "cycles/call, %.1f ins/call\n",
           func.name.c_str(), min_size, max_size, count, seed,
           stats.elapsed_ns(), stats.cycles(), stats.instructions());
  } else {
    printf("%-26s %zu-%zu bytes, %zu inputs, seed %u: %.1f ns/call\n",
           func.name.c_str(), min_size, max_size, count, seed,
           stats.elapsed_ns());
  }
  return true;
}

int main(int argc, char *argv[]) {
  const bool has_events = collector.has_events();
  if (!has_events) {
    std::cerr << "# Warning: Performance events not available on this system. "
                 "Under macOS and Linux, you may need to run with sudo or "
                 "configure performance counters."
              << std::endl;
  }
  size_t max_size = 128;
  const char *filename = nullptr;
  std::string selected_function = "validate_utf8";
  size_t step = 10;
  bool list_functions = false;
  bool all_functions = false;
  size_t random_min = 0;
  size_t random_max = 0;
  size_t random_count = 4096;
  uint32_t seed = 1234;

  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--max-size") == 0 && i + 1 < argc) {
      max_size = std::stoull(argv[++i]);
    } else if (strcmp(argv[i], "--function") == 0 && i + 1 < argc) {
      selected_function = argv[++i];
    } else if (strcmp(argv[i], "--step") == 0 && i + 1 < argc) {
      step = std::stoull(argv[++i]);
      if (step < 1)
        step = 1;
    } else if (strcmp(argv[i], "--random") == 0 && i + 2 < argc) {
      random_min = std::stoull(argv[++i]);
      random_max = std::stoull(argv[++i]);
      if (random_max < random_min || random_max == 0) {
        std::cerr << "--random needs min <= max and max > 0" << std::endl;
        return EXIT_FAILURE;
      }
    } else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) {
      random_count = std::stoull(argv[++i]);
      if (random_count < 1)
        random_count = 1;
    } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
      seed = uint32_t(std::stoul(argv[++i]));
    } else if (strcmp(argv[i], "--list") == 0) {
      list_functions = true;
    } else if (strcmp(argv[i], "--all") == 0) {
      all_functions = true;
    } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      std::cout << "Usage: " << argv[0] << " [options] [<filename>]"
                << std::endl;
      std::cout << "Options:" << std::endl;
      std::cout << "  --max-size <size>    Max size to benchmark (default 128)"
                << std::endl;
      std::cout << "  --function <name>    Function to benchmark (default "
                   "validate_utf8)"
                << std::endl;
      std::cout << "  --step <step>        Step size for sizes (default 10)"
                << std::endl;
      std::cout << "  --random <min> <max> Call the function on --count inputs "
                   "of random sizes in [min, max] bytes, in turn"
                << std::endl;
      std::cout << "  --count <n>          Number of random inputs (default "
                   "4096)"
                << std::endl;
      std::cout << "  --seed <s>           Seed for the random inputs (default "
                   "1234)"
                << std::endl;
      std::cout << "  --all                Run all available functions"
                << std::endl;
      std::cout << "  --list               List available functions"
                << std::endl;
      std::cout << "  --help               Show this help" << std::endl;
      return EXIT_SUCCESS;
    } else if (!filename) {
      filename = argv[i];
    } else {
      std::cerr << "Usage: " << argv[0] << " [options] [<filename>]"
                << std::endl;
      return EXIT_FAILURE;
    }
  }

  if (list_functions) {
    std::cout << "Available functions:" << std::endl;
    for (const auto &func : available_functions) {
      std::cout << "  " << func.name << std::endl;
    }
    return EXIT_SUCCESS;
  }

  const BenchmarkFunc *selected_func = nullptr;
  if (!all_functions) {
    // Find the selected function
    auto it = std::find_if(
        available_functions.begin(), available_functions.end(),
        [&](const BenchmarkFunc &f) { return f.name == selected_function; });
    if (it == available_functions.end()) {
      std::cerr << "Unknown function: " << selected_function << std::endl;
      std::cerr << "Use --list to see available functions" << std::endl;
      return EXIT_FAILURE;
    }
    selected_func = &(*it);
  }

  try {
    std::vector<char> data;
    size_t file_size;
    size_t actual_max;
    std::string input_desc;

    if (!filename) {
      data = std::vector<char>(max_size, 0);
      file_size = max_size;
      actual_max = max_size;
      input_desc = "default zero input";
    } else {
      data = read_file(filename);
      file_size = data.size();
      actual_max = simdutf::detail::min(max_size, file_size);
      input_desc = std::string("file: ") + filename;
    }

    if (random_max > 0) {
      max_size = std::max(max_size, random_max);
      if (!filename) {
        data = std::vector<char>(max_size, 0);
      } else if (data.size() < random_max) {
        std::cerr << "The input file is shorter than --random max" << std::endl;
        return EXIT_FAILURE;
      }
      std::vector<char> output(4 * max_size);
      printf("# Random sizes on %s, current system: %.*s\n", input_desc.c_str(),
             int(simdutf::get_active_implementation()->name().size()),
             simdutf::get_active_implementation()->name().data());
      bool success = true;
      if (all_functions) {
        for (const auto &func : available_functions) {
          success &= bench_random(func, data, output, random_min, random_max,
                                  random_count, seed, has_events);
        }
      } else {
        success = bench_random(*selected_func, data, output, random_min,
                               random_max, random_count, seed, has_events);
      }
      return success ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    std::vector<char> output(4 * max_size);

    if (all_functions) {
      for (const auto &func : available_functions) {
        printf("# Benchmarking %s on %s\n", func.name.c_str(),
               input_desc.c_str());
        printf("# Input size: %zu bytes\n", file_size);
        printf("# Max benchmark size: %zu bytes\n", actual_max);
        printf("# Current system: %.*s\n",
               int(simdutf::get_active_implementation()->name().size()),
               simdutf::get_active_implementation()->name().data());
        printf("\n");

        print_table_header(has_events);

        for (size_t size = 1; size <= actual_max; size += step) {
          auto benchmark_lambda =
              func.maker(std::span<const char>(data.data(), size),
                         std::span<char>(output.data(), output.size()));
          time_stats stats = bench(benchmark_lambda);

          print_table_row(size, stats, has_events);
        }
        printf("\n");
      }
    } else {
      printf("# Benchmarking %s on %s\n", selected_func->name.c_str(),
             input_desc.c_str());
      printf("# Input size: %zu bytes\n", file_size);
      printf("# Max benchmark size: %zu bytes\n", actual_max);
      printf("# Current system: %.*s\n",
             int(simdutf::get_active_implementation()->name().size()),
             simdutf::get_active_implementation()->name().data());
      printf("\n");

      print_table_header(has_events);

      for (size_t size = 1; size <= actual_max; size += step) {
        auto benchmark_lambda =
            selected_func->maker(std::span<const char>(data.data(), size),
                                 std::span<char>(output.data(), output.size()));
        time_stats stats = bench(benchmark_lambda);

        print_table_row(size, stats, has_events);
      }
    }

    return EXIT_SUCCESS;
  } catch (const std::exception &e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return EXIT_FAILURE;
  }
}

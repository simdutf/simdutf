#include "simdutf.h"

#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

class ArgumentError : public std::runtime_error {
public:
  explicit ArgumentError(const std::string &msg) : std::runtime_error(msg) {}
};

class CommandLine {
public:
  std::FILE *current_file{NULL};
  std::string input_file{"-"};
  std::string output_file{"-"};
  int wrap_cols{0};
  int current_col{0};
  bool is_stdin{false};
  bool ignore_garbage{false};
  bool output_specified{false};

  ~CommandLine() {
    if (current_file != NULL && !is_stdin) {
      fclose(current_file);
    }
  }
  static CommandLine parse_and_validate_arguments(int argc, char *argv[],
                                                  bool gnumode);
  bool run_procedure(std::FILE *fpout);
  bool encode_to(std::FILE *fpout);
  bool decode_to(std::FILE *fpout);
  bool decode_last_group(std::FILE *fpout, const char *group, size_t count);
  bool run();
  std::pair<bool, size_t> load_chunk(char *input_data, size_t chunk_size,
                                     size_t offset);
  void write_to_file_descriptor(std::FILE *fp, const char *data, size_t length);
  void write_with_wrapping(std::FILE *fp, const char *data, size_t length,
                           int &current_col, int wrap_cols);
  static void show_help(const std::string &command_name, bool gnumode);
  bool decode = false; // default: encode for both fastbase64 and coreutils
};

CommandLine CommandLine::parse_and_validate_arguments(int argc, char *argv[],
                                                      bool gnumode) {
  CommandLine cmdline;
  std::vector<std::string> positional;
  std::string command_name = argv[0];
  cmdline.wrap_cols =
      gnumode ? 76 : 0; // default wrap: 76 for coreutils, 0 for fastbase64
  size_t i = 1;
  while (i < argc) {
    std::string arg = argv[i];
    if (arg == "-b" || arg == "--break") {
      if (i + 1 >= argc) {
        throw ArgumentError("Missing value for " + arg);
      }
      std::string val = argv[i + 1];
      size_t pos;
      try {
        cmdline.wrap_cols = std::stoi(val, &pos);
      } catch (const std::exception &) {
        throw ArgumentError("Invalid break value: " + val);
      }
      if (pos != val.length()) {
        throw ArgumentError("Invalid break value: " + val);
      }
      if (cmdline.wrap_cols < 0) {
        throw ArgumentError("Break columns must be non-negative");
      }
      cmdline.decode = false; // -b implies encode
      i += 2;
    } else if (arg == "-w") {
      if (i + 1 >= argc) {
        throw ArgumentError("Missing value for " + arg);
      }
      std::string val = argv[i + 1];
      size_t pos;
      try {
        cmdline.wrap_cols = std::stoi(val, &pos);
      } catch (const std::exception &) {
        throw ArgumentError("Invalid wrap value: " + val);
      }
      if (pos != val.length()) {
        throw ArgumentError("Invalid wrap value: " + val);
      }
      if (cmdline.wrap_cols < 0) {
        throw ArgumentError("Wrap columns must be non-negative");
      }
      cmdline.decode = false; // -w implies encode
      i += 2;
    } else if (arg.substr(0, 7) == "--wrap=") {
      std::string val = arg.substr(7);
      size_t pos;
      try {
        cmdline.wrap_cols = std::stoi(val, &pos);
      } catch (const std::exception &) {
        throw ArgumentError("Invalid wrap value: " + val);
      }
      if (pos != val.length()) {
        throw ArgumentError("Invalid wrap value: " + val);
      }
      if (cmdline.wrap_cols < 0) {
        throw ArgumentError("Wrap columns must be non-negative");
      }
      cmdline.decode = false; // --wrap implies encode
      i++;
    } else if (arg.substr(0, 8) == "--break=") {
      std::string val = arg.substr(8);
      size_t pos;
      try {
        cmdline.wrap_cols = std::stoi(val, &pos);
      } catch (const std::exception &) {
        throw ArgumentError("Invalid break value: " + val);
      }
      if (pos != val.length()) {
        throw ArgumentError("Invalid break value: " + val);
      }
      if (cmdline.wrap_cols < 0) {
        throw ArgumentError("Break columns must be non-negative");
      }
      cmdline.decode = false; // --break= implies encode
      i++;
    } else if (arg.substr(0, 8) == "--input=") {
      if (gnumode) {
        throw ArgumentError("Unknown option: " + arg);
      }
      cmdline.input_file = arg.substr(8);
      i++;
    } else if (arg.substr(0, 9) == "--output=") {
      cmdline.output_file = arg.substr(9);
      cmdline.output_specified = true;
      i++;
    } else if (arg == "-d" || arg == "-D" || arg == "--decode") {
      cmdline.decode = true;
      i++;
    } else if (arg == "-e" || arg == "--encode") {
      cmdline.decode = false;
      i++;
    } else if (arg == "--ignore-garbage") {
      cmdline.ignore_garbage = true;
      i++;
    } else if (arg == "-n" || arg == "--noerrcheck") {
      if (!gnumode) {
        throw ArgumentError("Unknown option: " + arg);
      }
      cmdline.ignore_garbage = true;
      i++;
    } else if (arg == "-h" || arg == "--help") {
      show_help(command_name, gnumode);
      exit(EXIT_SUCCESS);
    } else if (arg == "-i") {
      if (gnumode) {
        cmdline.ignore_garbage = true;
        i++;
      } else {
        if (i + 1 >= argc) {
          throw ArgumentError("Missing value for " + arg);
        }
        cmdline.input_file = argv[i + 1];
        i += 2;
      }
    } else if (arg == "--input") {
      if (gnumode) {
        throw ArgumentError("Unknown option: " + arg);
      }
      if (i + 1 >= argc) {
        throw ArgumentError("Missing value for " + arg);
      }
      cmdline.input_file = argv[i + 1];
      i += 2;
    } else if (arg == "-o" || arg == "--output") {
      if (i + 1 >= argc) {
        throw ArgumentError("Missing value for " + arg);
      }
      cmdline.output_file = argv[i + 1];
      cmdline.output_specified = true;
      i += 2;
    } else if (arg == "--version") {
      printf("fastbase64 version %s\n", SIMDUTF_VERSION);
      exit(EXIT_SUCCESS);
    } else if (arg[0] == '-' && arg != "-") {
      throw ArgumentError("Unknown option: " + arg);
    } else {
      positional.push_back(arg);
      i++;
    }
  }

  // Handle positional arguments
  if (positional.size() > 0) {
    cmdline.input_file = positional[0];
  }
  if (positional.size() > 1 && !cmdline.output_specified) {
    cmdline.output_file = positional[1];
  }
  if (positional.size() > 2) {
    throw ArgumentError("Too many positional arguments");
  }

  return cmdline;
}

bool CommandLine::run() {
  // Open input file
  if (input_file == "-") {
    current_file = stdin;
    is_stdin = true;
  } else {
    current_file = std::fopen(input_file.c_str(), "rb");
    if (current_file == NULL) {
      throw std::runtime_error("Could not open input file: " + input_file +
                               ": " + std::string(strerror(errno)));
    }
  }

  // Open output file
  if (output_file == "-") {
    return run_procedure(stdout);
  } else {
    struct FileDeleter {
      void operator()(FILE *fp) const {
        if (fp) {
          if (fclose(fp) != 0) {
            // Note: We do our best to close the file, but
            // if fclose fails, there's not much we can do. We ignore
            // the error.
          }
        }
      }
    };
    std::unique_ptr<FILE, FileDeleter> fp(fopen(output_file.c_str(), "wb"));
    if (!fp) {
      fprintf(stderr, "Could not open output file: %s: %s\n",
              output_file.c_str(), strerror(errno));
      return false;
    }
    bool result = run_procedure(fp.get());
    if (result) {
      FILE *raw = fp.release();
      if (fclose(raw) != 0) {
        throw std::runtime_error("Failed to close output file: " + output_file +
                                 ": " + std::string(strerror(errno)));
      }
    }
    return result;
  }
}

bool CommandLine::run_procedure(std::FILE *fpout) {
  if (decode) {
    return decode_to(fpout);
  } else {
    return encode_to(fpout);
  }
}

// load_chunk returns a pair of a boolean and a size_t, the boolean is true
// until we reach the end of the stream, the size_t is the number of bytes read.
std::pair<bool, size_t>
CommandLine::load_chunk(char *input_data, size_t chunk_size, size_t offset) {
  size_t bytes_read =
      std::fread(input_data + offset, 1, chunk_size - offset, current_file);
  if (std::ferror(current_file)) {
    throw std::runtime_error("Error while reading:" +
                             std::string(strerror(errno)));
  }
  if (std::feof(current_file)) { // Check if current_file is done

    return {false, bytes_read};
  }
  return {true, bytes_read};
}

void CommandLine::write_to_file_descriptor(std::FILE *fp, const char *data,
                                           size_t length) {
  if (fp == NULL) {
    throw std::runtime_error("File pointer is NULL");
  }
  size_t bytes_written = std::fwrite(data, 1, length, fp);
  if (bytes_written != length) {
    throw std::runtime_error("Failed to write: " +
                             std::string(strerror(errno)));
  }
}

void CommandLine::write_with_wrapping(std::FILE *fp, const char *data,
                                      size_t length, int &current_col,
                                      int wrap_cols) {
  if (fp == NULL) {
    throw std::runtime_error("File pointer is NULL");
  }
  if (wrap_cols <= 0) { // This should never happen but we want to be safe.
    write_to_file_descriptor(fp, data, length);
    return;
  }
  size_t i = 0;
  while (i < length) {
    if (current_col >= wrap_cols) {
      if (std::fputc('\n', fp) == EOF) {
        throw std::runtime_error("Failed to write: " +
                                 std::string(strerror(errno)));
      }
      current_col = 0;
    }
    int remaining = wrap_cols - current_col;
    size_t to_write = simdutf::detail::min((size_t)remaining, length - i);
    if (std::fwrite(data + i, 1, to_write, fp) != to_write) {
      throw std::runtime_error("Failed to write: " +
                               std::string(strerror(errno)));
    }
    current_col += static_cast<int>(to_write);
    i += to_write;
  }
}

bool CommandLine::decode_last_group(std::FILE *fpout, const char *group,
                                    size_t count) {
  std::array<char, 4> input{'=', '=', '=', '='};
  std::array<char, 3> output;
  std::memcpy(input.data(), group, count);
  const simdutf::full_result r = simdutf::base64_to_binary_details(
      input.data(), input.size(), output.data(), simdutf::base64_default,
      simdutf::last_chunk_handling_options::strict);
  if (r.error != simdutf::error_code::SUCCESS) {
    fprintf(stderr, "The base64 input contained non-zero padding bits.\n");
    return false;
  }
  write_to_file_descriptor(fpout, output.data(), r.output_count);
  return true;
}

bool CommandLine::decode_to(std::FILE *fpout) {
  const size_t chunk_size = 65536;
  std::array<char, chunk_size> input_data;
  std::array<char, (chunk_size + 3) / 4 * 3> output_buffer;
  const simdutf::base64_options options =
      ignore_garbage ? simdutf::base64_options::base64_default_accept_garbage
                     : simdutf::base64_options::base64_default;
  size_t pos = 0;
  size_t offset = 0;
  std::array<size_t, 4> kept{};
  auto position = [&](size_t i) { return i < offset ? kept[i] : pos + i; };
  auto invalid_character = [](size_t where) {
    fprintf(stderr, "Invalid base64 character at position %zu.\n", where);
    return false;
  };
  auto invalid_length = []() {
    fprintf(stderr, "The base64 input contained an invalid number of "
                    "characters or could not be read.\n");
    return false;
  };

  bool more = true;
  while (more) {
    auto p = load_chunk(input_data.data(), chunk_size, offset);
    more = p.first;
    const size_t total_input = p.second + offset;
    size_t begin = 0;
    std::array<char, 4> group{};
    std::array<size_t, 4> group_position{};
    size_t count = 0;
    while (begin < total_input) {
      const char *start = input_data.data() + begin;
      const void *found = std::memchr(start, '=', total_input - begin);
      const size_t end =
          found ? size_t(static_cast<const char *>(found) - input_data.data())
                : total_input;
      simdutf::full_result r = simdutf::base64_to_binary_details(
          start, end - begin, output_buffer.data(), options,
          simdutf::last_chunk_handling_options::stop_before_partial);
      if (r.error == simdutf::error_code::INVALID_BASE64_CHARACTER) {
        return invalid_character(position(begin + r.input_count));
      }
      if (r.error != simdutf::error_code::SUCCESS) {
        fprintf(stderr, "Unexpected error during base64 decoding.\n");
        return false;
      }
      write_to_file_descriptor(fpout, output_buffer.data(), r.output_count);

      count = 0;
      for (size_t i = begin + r.input_count; i < end; ++i) {
        if (simdutf::base64_valid(input_data[i], options)) {
          if (count == 3) {
            fprintf(stderr, "Unexpected error during base64 decoding.\n");
            return false;
          }
          group[count] = input_data[i];
          group_position[count++] = position(i);
        }
      }
      begin = end;
      if (!found) {
        break;
      }

      const size_t padding = position(end);
      if (count < 2) {
        return invalid_character(padding);
      }
      group[count] = '=';
      group_position[count++] = padding;
      begin++;
      if (count == 3) {
        while (begin < total_input && input_data[begin] != '=' &&
               !simdutf::base64_valid(input_data[begin], options) &&
               simdutf::base64_ignorable(input_data[begin], options)) {
          begin++;
        }
        if (begin == total_input) {
          break;
        }
        if (input_data[begin] != '=') {
          return invalid_character(padding);
        }
        begin++;
      }
      if (!decode_last_group(fpout, group.data(), count == 3 ? 2 : 3)) {
        return false;
      }
      count = 0;
    }
    pos += total_input - count;
    offset = count;
    for (size_t i = 0; i < count; ++i) {
      input_data[i] = group[i];
      kept[i] = group_position[i];
    }
  }
  if (offset == 0) {
    return true;
  }
  if (offset == 1 || input_data[offset - 1] == '=') {
    return invalid_length();
  }
  return decode_last_group(fpout, input_data.data(), offset);
}

bool CommandLine::encode_to(std::FILE *fpout) {
  const size_t chunk_size = 49152;
  std::array<char, chunk_size> input_data;
  std::array<char, (chunk_size + 2) / 3 * 4> output_buffer;
  size_t offset = 0;
  this->current_col = 0;
  // load_chunk returns a pair of a boolean and a size_t, the boolean is true
  // until we reach the end of the stream, the size_t is the number of bytes
  // read.
  for (auto p = load_chunk(input_data.data(), chunk_size, offset); p.second > 0;
       p = load_chunk(input_data.data(), chunk_size, offset)) {
    // We have read p.second bytes, and we have offset bytes left from the
    // previous chunk.
    size_t total_bytes = p.second + offset;
    // If we have reached the end of the file, we write the output and return
    // true.
    if (!p.first) {
      // We finish the file
      size_t output_size = simdutf::binary_to_base64(
          input_data.data(), total_bytes, output_buffer.data());
      if (this->wrap_cols == 0) {
        write_to_file_descriptor(fpout, output_buffer.data(), output_size);
      } else {
        write_with_wrapping(fpout, output_buffer.data(), output_size,
                            this->current_col, this->wrap_cols);
      }
      if (std::fputc('\n', fpout) == EOF) {
        throw std::runtime_error("Failed to write: " +
                                 std::string(strerror(errno)));
      }
      return true;
    }
    // We want to write the data in chunks of 4 bytes and read blocks of
    // 3 bytes. We keep the last 0, 1 or 2 bytes in the input buffer.
    offset = total_bytes % 3;
    total_bytes -= offset;
    size_t output_size = simdutf::binary_to_base64(
        input_data.data(), total_bytes, output_buffer.data());
    if (this->wrap_cols == 0) {
      write_to_file_descriptor(fpout, output_buffer.data(), output_size);
    } else {
      write_with_wrapping(fpout, output_buffer.data(), output_size,
                          this->current_col, this->wrap_cols);
    }
    // Copy 0, 1 or 2 bytes to the start of the input buffer.
    memcpy(input_data.data(), input_data.data() + total_bytes, offset);
  }
  write_to_file_descriptor(fpout, "\n", 1);
  return true;
}

void CommandLine::show_help(const std::string &command_name, bool gnumode) {
  // The usage line omits [OUTPUTFILE] even though the tool supports a second
  // positional output filename. It is intentional (for simplicity).
  printf("Usage: %s [OPTIONS] [INPUTFILE]\n\n", command_name.c_str());
  if (gnumode) {
    printf(
        "Encodes or decodes base64 data with GNU coreutils compatibility.\n\n");
  } else {
    printf("Encodes or decodes base64 data using the high-performance simdutf "
           "library.\n\n");
  }
  printf("  -b, --break=NUM   break encoded output up into lines of length NUM "
         "(default %s)\n",
         gnumode ? "76" : "0, meaning no breaks");
  printf("  -w, --wrap=NUM    same as -b\n");
  printf("  -d, -D, --decode   decode input\n");
  printf("  -e, --encode       encode input (default)\n");
  printf(
      "  --ignore-garbage   when decoding, ignore non-alphabet characters\n");
  printf("  -h, --help         display this message\n");
  if (gnumode) {
    printf("  -i, -n, --noerrcheck  same as --ignore-garbage\n");
  } else {
    printf("  -i, --input=FILE   input file (default: \"-\" for stdin)\n");
  }
  printf("  -o, --output=FILE  output file (default: \"-\" for stdout)\n");
  printf("  --version          output version information and exit\n\n");
  printf("With no INPUTFILE, or when INPUTFILE is -, read standard input.\n");
  printf("If a second filename is specified, it is used as the output file.\n");
  printf("Otherwise, output is redirected to standard output.\n");
}

int main(int argc, char *argv[]) {
  std::string progname = argv[0];
  // Detect if we are running in GNU mode by checking if the program name
  // contains "coreutils". Technically, this would allow a program called
  // potatocoreutilsmywife to trigger GNU mode, but it is a simple heuristic
  // that should work in practice.
  std::filesystem::path exe_path(progname);
  std::string exe_name = exe_path.filename().string();
  bool gnumode = (exe_name.find("coreutils") != std::string::npos);
  try {
    CommandLine cmdline =
        CommandLine::parse_and_validate_arguments(argc, argv, gnumode);
    return cmdline.run() ? EXIT_SUCCESS : EXIT_FAILURE;
  } catch (const ArgumentError &e) {
    fprintf(stderr, "%s\n", e.what());
    CommandLine::show_help(argv[0], gnumode);
    return EXIT_FAILURE;
  } catch (const std::exception &e) {
    fprintf(stderr, "%s\n", e.what());
    return EXIT_FAILURE;
  }
}

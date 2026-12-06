/*
 * Copyright (C) 2020 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <libdebuggerd/tombstone_proto_to_text.h>
#include <libdebuggerd/utility_host.h>

#include <signal.h>
#include <algorithm>
#include <format>
#include <functional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <android-base/strings.h>
#include <android-base/unique_fd.h>

#include "libdebuggerd/utility_host.h"
#include "tombstone.pb.h"

using SymbolizeCallbackType = std::function<std::string(const BacktraceFrame& frame)>;

namespace tombstone_proto_to_text {

// Section 1: Architecture & Hardware Helpers.
static constexpr std::string_view abi_string(Architecture arch) {
  switch (arch) {
    case Architecture::ARM32:
      return "arm";
    case Architecture::ARM64:
      return "arm64";
    case Architecture::RISCV64:
      return "riscv64";
    case Architecture::X86:
      return "x86";
    case Architecture::X86_64:
      return "x86_64";
    default:
      return "<unknown>";
  }
}

static constexpr int pointer_width(Architecture arch) {
  switch (arch) {
    case Architecture::ARM32:
      return 4;
    case Architecture::ARM64:
      return 8;
    case Architecture::RISCV64:
      return 8;
    case Architecture::X86:
      return 4;
    case Architecture::X86_64:
      return 8;
    default:
      return 8;
  }
}

static constexpr uint64_t untag_address(Architecture arch, uint64_t addr) {
  if (arch == Architecture::ARM64) {
    return addr & ((1ULL << 56) - 1);
  }
  return addr;
}

static std::string_view get_crash_type(const Thread& thread, const std::string& reg_name,
                                       const uint64_t write_mask) {
  for (const auto& reg : thread.registers()) {
    if (reg.name() == reg_name) {
      if (reg.u64() & write_mask) {
        return " (write)";
      }
      return " (read)";
    }
  }
  return "";
}

static std::string_view get_read_write_desc(const Architecture& arch, const Thread& thread) {
  switch (arch) {
    case Architecture::ARM32:
      return get_crash_type(thread, "error_code", (1U << 11));
    case Architecture::ARM64:
      return get_crash_type(thread, "esr", (1U << 6));
    case Architecture::X86:
    case Architecture::X86_64:
      return get_crash_type(thread, "err", (1U << 1));
    default:
      return "";
  }
}

// Section 2: Component Formatting Helpers.
static std::string print_register_row(int word_size,
                                      const std::vector<std::pair<std::string, uint64_t>>& row) {
  std::string output = "  ";
  for (const auto& [name, value] : row) {
    output += std::format("  {0:<3} {2:0>{1}x}", name, 2 * word_size, value);
  }
  output += "\n";
  return output;
}

static const MemoryMapping find_map(const Tombstone& tombstone, uint64_t addr) {
  for (const auto& map : tombstone.memory_mappings()) {
    if (addr >= map.begin_address() && addr < map.end_address()) {
      return map;
    }
  }
  return {};
}

static std::string print_thread_header(const Tombstone& tombstone, const Thread& thread) {
  std::string thread_header;
  std::string_view process_name = "<unknown>";
  if (!tombstone.executable_name().empty()) {
    thread_header += std::format("Executable: {}\n", tombstone.executable_name());
  } else {
    thread_header += "Executable: <unknown>\n";
  }
  if (!tombstone.command_line().empty()) {
    process_name = tombstone.command_line()[0];
    thread_header +=
        std::format("Cmdline: {}\n", android::base::Join(tombstone.command_line(), " "));
  } else {
    thread_header += "Cmdline: <unknown>\n";
  }
  if (tombstone.ppid() == 0) {
    thread_header += std::format("pid: {}, tid: {}, name: {}  >>> {} <<<\n", tombstone.pid(),
                                 thread.id(), thread.name(), process_name);
  } else {
    thread_header +=
        std::format("pid: {}, ppid: {}, tid: {}, name: {}  >>> {} <<<\n", tombstone.pid(),
                    tombstone.ppid(), thread.id(), thread.name(), process_name);
  }
  thread_header += std::format("uid: {}\n", tombstone.uid());
  if (thread.tagged_addr_ctrl() != -1) {
    thread_header += std::format("tagged_addr_ctrl: {:016x}{}\n", thread.tagged_addr_ctrl(),
                                 describe_tagged_addr_ctrl(thread.tagged_addr_ctrl()));
  }
  if (thread.pac_enabled_keys() != -1) {
    thread_header += std::format("pac_enabled_keys: {:016x}{}\n", thread.pac_enabled_keys(),
                                 describe_pac_enabled_keys(thread.pac_enabled_keys()));
  }

  if (tombstone.arch() == Architecture::ARM64) {
    // See if the esr register exists.
    for (const auto& reg : thread.registers()) {
      if (reg.name() == "esr" && reg.u64() != 0U) {
        thread_header += std::format("esr: {:016x} {}\n", reg.u64(), describe_esr(reg.u64()));
        break;
      }
    }
  }
  return thread_header;
}

static std::string print_backtrace(
    SymbolizeCallbackType symbolize, const Tombstone& tombstone,
    const google::protobuf::RepeatedPtrField<BacktraceFrame>& backtrace, bool display_sp) {
  std::string output;
  int index = 0;
  for (const auto& frame : backtrace) {
    std::string function;
    if (!frame.function_name().empty()) {
      function = std::format(" ({}+{})", frame.function_name(), frame.function_offset());
    }

    std::string build_id;
    if (!frame.build_id().empty()) {
      build_id = std::format(" (BuildId: {})", frame.build_id());
    }

    int ptr_width = pointer_width(tombstone.arch()) * 2;

    auto line = std::format("      #{:02} pc {:0>{}x}", index++, frame.rel_pc(), ptr_width);

    if (display_sp) {
      line += std::format(" sp {:0>{}x}", frame.sp(), ptr_width);

      if (index < static_cast<int>(backtrace.size())) {
        const MemoryMapping sp_map = find_map(tombstone, frame.sp());
        uint64_t next_sp = backtrace[index].sp();
        const MemoryMapping next_sp_map = find_map(tombstone, next_sp);

        if (sp_map.begin_address() == 0 && sp_map.end_address() == 0) {
          line += "(unknown map)";
        } else {
          bool new_map_set = false;
          if (sp_map.begin_address() == next_sp_map.begin_address()) {
            // The sp is in the same map as the next frame, show stack frame size.
            line += std::format(
                "+{}", (next_sp > frame.sp()) ? next_sp - frame.sp() : frame.sp() - next_sp);
          } else {
            line += "(new map";
            new_map_set = true;
          }
          if (!sp_map.read() || !sp_map.write()) {
            if (new_map_set) {
              line += " is not rw)";
            } else {
              line += "(map is not rw)";
            }
          } else if (new_map_set) {
            line += ")";
          }
        }
      }
    }
    line += "  " + frame.file_name();
    if (frame.file_map_offset() != 0) {
      line += std::format(" (offset 0x{:x})", frame.file_map_offset());
    }
    line += function + build_id;
    output += line + "\n";

    output += symbolize(frame);
  }

  return output;
}

static std::string print_thread_backtrace(SymbolizeCallbackType symbolize,
                                          const Tombstone& tombstone, const Thread& thread,
                                          bool display_sp) {
  std::string output;
  output += std::format("{} total frames\n", thread.current_backtrace().size());
  output += "backtrace:\n";
  if (!thread.backtrace_note().empty()) {
    output += "  NOTE: " + android::base::Join(thread.backtrace_note(), "\n  NOTE: ");
  }
  output += print_backtrace(symbolize, tombstone, thread.current_backtrace(), display_sp);
  return output;
}

static std::string print_thread_memory_dump(const Tombstone& tombstone, const Thread& thread) {
  static constexpr size_t bytes_per_line = 16;
  static_assert(bytes_per_line == kTagGranuleSize);

  std::string output;
  int word_size = pointer_width(tombstone.arch());
  for (const auto& mem : thread.memory_dump()) {
    output += "\n";
    if (mem.mapping_name().empty()) {
      output += std::format("memory near {}:\n", mem.register_name());
    } else {
      output += std::format("memory near {} ({}):\n", mem.register_name(), mem.mapping_name());
    }
    uint64_t addr = mem.begin_address();
    for (size_t offset = 0; offset < mem.memory().size(); offset += bytes_per_line) {
      uint64_t tagged_addr = addr;
      if (mem.has_arm_mte_metadata() &&
          mem.arm_mte_metadata().memory_tags().size() > offset / kTagGranuleSize) {
        tagged_addr |=
            static_cast<uint64_t>(mem.arm_mte_metadata().memory_tags()[offset / kTagGranuleSize])
            << 56;
      }

      std::string line = std::format("    {:0>{}x}", tagged_addr + offset, word_size * 2);
      std::string mappings;

      size_t bytes = std::min(bytes_per_line, mem.memory().size() - offset);
      for (size_t i = 0; i < bytes; i += word_size) {
        uint64_t word = 0;

        // Assumes little-endian, but what doesn't?
        memcpy(&word, mem.memory().data() + offset + i, word_size);

        line += std::format(" {:0>{}x}", word, word_size * 2);

        mappings += " ";
        auto map = find_map(tombstone, word);
        if (map.begin_address() == 0 && map.end_address() == 0) {
          mappings += "XXX";
        } else if (map.mapping_name().empty()) {
          mappings += std::format("anonyous_{:0>{}x}", map.begin_address(), word_size * 2);
        } else {
          mappings += map.mapping_name();
        }
        mappings += ",";
      }

      mappings.pop_back();  // remove trailing ','

      char ascii[bytes_per_line + 1];

      memset(ascii, '.', sizeof(ascii));
      ascii[bytes_per_line] = '\0';

      for (size_t i = 0; i < bytes; ++i) {
        uint8_t byte = mem.memory()[offset + i];
        if (byte >= 0x20 && byte < 0x7f) {
          ascii[i] = byte;
        }
      }

      output += std::format("{}  {}  [{} ]\n", line, ascii, mappings);
    }
  }
  return output;
}

static std::string print_tag_dump(const Tombstone& tombstone) {
  if (!tombstone.has_signal_info()) return "";

  const Signal& signal = tombstone.signal_info();

  if (!signal.has_fault_address() || !signal.has_fault_adjacent_metadata()) {
    return "";
  }

  const MemoryDump& memory_dump = signal.fault_adjacent_metadata();

  if (!memory_dump.has_arm_mte_metadata() || memory_dump.arm_mte_metadata().memory_tags().empty()) {
    return "";
  }

  const std::string& tags = memory_dump.arm_mte_metadata().memory_tags();
  std::string output;
  output += std::format("Memory tags around the fault address (0x{:x}), one tag per {} bytes:\n",
                        signal.fault_address(), kTagGranuleSize);
  constexpr uintptr_t kRowStartMask = ~(kNumTagColumns * kTagGranuleSize - 1);

  size_t tag_index = 0;
  size_t num_tags = tags.length();
  uintptr_t fault_granule =
      untag_address(tombstone.arch(), signal.fault_address()) & ~(kTagGranuleSize - 1);
  for (size_t row = 0; tag_index < num_tags; ++row) {
    uintptr_t row_addr =
        (memory_dump.begin_address() + row * kNumTagColumns * kTagGranuleSize) & kRowStartMask;
    std::string row_contents;
    bool row_has_fault = false;

    for (size_t column = 0; column < kNumTagColumns; ++column) {
      uintptr_t granule_addr = row_addr + column * kTagGranuleSize;
      if (granule_addr < memory_dump.begin_address() ||
          granule_addr >= memory_dump.begin_address() + num_tags * kTagGranuleSize) {
        row_contents += " . ";
      } else if (granule_addr == fault_granule) {
        row_contents += std::format("[{:x}]", tags[tag_index++]);
        row_has_fault = true;
      } else {
        row_contents += std::format(" {:x} ", tags[tag_index++]);
      }
    }

    if (row_contents.back() == ' ') {
      row_contents.pop_back();
    }

    output +=
        std::format("{}0x{:x}:{}\n", row_has_fault ? "    =>" : "      ", row_addr, row_contents);
  }

  return output;
}

static std::string print_memory_maps(const Tombstone& tombstone) {
  if (tombstone.memory_mappings().empty()) {
    return "No memory maps found\n";
  }

  std::string output;
  const int word_size = pointer_width(tombstone.arch());
  std::function<std::string(uint64_t)> format_pointer = [word_size](uint64_t ptr) -> std::string {
    if (word_size == 8) {
      return std::format("{:08x}'{:08x}", ptr >> 32, ptr & 0xFFFFFFFF);
    }
    return std::format("{:0>{}x}", ptr, word_size * 2);
  };

  std::string memory_map_header =
      std::format("memory map ({} {}):", tombstone.memory_mappings().size(),
                  tombstone.memory_mappings().size() == 1 ? "entry" : "entries");

  const Signal& signal_info = tombstone.signal_info();
  bool has_fault_address = signal_info.has_fault_address();
  uint64_t fault_address = untag_address(tombstone.arch(), signal_info.fault_address());
  bool preamble_printed = false;
  bool printed_fault_address_marker = false;
  for (const auto& map : tombstone.memory_mappings()) {
    if (!preamble_printed) {
      preamble_printed = true;
      if (has_fault_address) {
        if (fault_address < map.begin_address()) {
          memory_map_header +=
              std::format("\n--->Fault address falls at {} before any mapped regions",
                          format_pointer(fault_address));
          printed_fault_address_marker = true;
        } else {
          memory_map_header += " (fault address prefixed with --->)";
        }
      }
      output += memory_map_header + "\n";
    }

    std::string line = "    ";
    if (has_fault_address && !printed_fault_address_marker) {
      if (fault_address < map.begin_address()) {
        printed_fault_address_marker = true;
        output += std::format("--->Fault address falls at {} between mapped regions\n",
                              format_pointer(fault_address));
      } else if (fault_address >= map.begin_address() && fault_address < map.end_address()) {
        printed_fault_address_marker = true;
        line = "--->";
      }
    }
    line += std::format("{}-{} ", format_pointer(map.begin_address()),
                        format_pointer(map.end_address() - 1));

    std::string flags_str("---");
    if (map.read()) flags_str[0] = 'r';
    if (map.write()) flags_str[1] = 'w';
    if (map.execute()) flags_str[2] = 'x';
    line += flags_str;
    line += std::format("  {:8x}  {:8x}", map.offset(), map.end_address() - map.begin_address());
    if (!map.mapping_name().empty()) {
      line += std::format("  {}", map.mapping_name());

      if (!map.build_id().empty()) {
        line += std::format(" (BuildId: {})", map.build_id());
      }

      if (map.load_bias() != 0) {
        line += std::format(" (load bias 0x{:x})", map.load_bias());
      }
    }

    output += line + "\n";
    if (!map.vmflags().empty()) {
      // The spacing should cause the vm flags string to line up with the rw-
      // from the map line.
      // For 64 bit platforms, space length:
      //   17(map addr) * 2 + 1(dash) + 1(space)- 9(VmFlags: )
      // For 32 bit platforms, space length:
      //   8(map addr) * 2 + 1(dash) + 1(space) - 9(VmFlags: )
      output += std::format("    {:{}}VmFlags: {}\n", " ",
                            pointer_width(tombstone.arch()) == 8 ? 27 : 9, map.vmflags());
    }
  }

  if (has_fault_address && !printed_fault_address_marker) {
    output += std::format("--->Fault address falls at {} after any mapped regions\n",
                          format_pointer(fault_address));
  }

  return output;
}

std::string print_thread(SymbolizeCallbackType symbolize, const Tombstone& tombstone,
                         const Thread& thread, bool display_sp) {
  return print_thread_header(tombstone, thread) + get_registers(tombstone.arch(), thread) +
         print_thread_backtrace(symbolize, tombstone, thread, display_sp) + "\n" +
         print_thread_memory_dump(tombstone, thread);
}

static std::string print_main_thread(SymbolizeCallbackType symbolize, const Tombstone& tombstone,
                                     const Thread& thread, bool display_sp) {
  return get_main_thread_summary(symbolize, tombstone, thread, display_sp) +
         get_main_thread_details(tombstone, thread);
}

// Section 3: Public Getters (Section Printers).
std::string get_header(const Tombstone& tombstone) {
  std::string header = "";
  header += std::format("LineageOS Version: '{}'\n", tombstone.lineage_version());
  header += std::format("Build fingerprint: '{}'\n", tombstone.build_fingerprint());
  if (!tombstone.kernel_release().empty()) {
    header += std::format("Kernel Release: '{}'\n", tombstone.kernel_release());
  }
  header += std::format("Revision: '{}'\n", tombstone.revision());
  header += std::format("ABI: '{}'\n", abi_string(tombstone.arch()));
  if (tombstone.guest_arch() != Architecture::NONE) {
    header += std::format("Guest architecture: '{}'\n", abi_string(tombstone.guest_arch()));
  }
  header += std::format("Timestamp: {}\n", tombstone.timestamp());
  header += std::format("Process uptime: {}s\n", tombstone.process_uptime());
  // only print this info if the page size is not 4k or has been in 16k mode
  if (tombstone.page_size() != 4096) {
    header += std::format("Page size: {} bytes\n", tombstone.page_size());
  } else if (tombstone.has_been_16kb_mode()) {
    header += "Has been in 16 KB mode before: yes\n";
  }
  return header;
}

std::string get_signal_info(const Tombstone& tombstone) {
  std::string output;
  if (!tombstone.has_signal_info()) {
    return output.append("signal information missing\n");
  }
  const Signal& signal_info = tombstone.signal_info();
  std::string sender_desc;
  if (signal_info.has_sender()) {
    sender_desc =
        std::format(" from pid {}, uid {}", signal_info.sender_pid(), signal_info.sender_uid());
  }

  std::string fault_addr_desc;
  if (signal_info.has_fault_address()) {
    fault_addr_desc =
        std::format("0x{:0>{}x}", signal_info.fault_address(), 2 * pointer_width(tombstone.arch()));
    const auto& threads = tombstone.threads();
    auto main_thread_it = threads.find(tombstone.tid());
    if (main_thread_it != threads.end()) {
      fault_addr_desc += get_read_write_desc(tombstone.arch(), main_thread_it->second);
    }
  } else {
    fault_addr_desc = "--------";
  }

  output += std::format("signal {} ({}), code {} ({}{}), fault addr {}\n", signal_info.number(),
                        signal_info.name(), signal_info.code(), signal_info.code_name(),
                        sender_desc, fault_addr_desc);

  if (tombstone.causes_size() == 1) {
    output += std::format("Cause: {}\n", tombstone.causes(0).human_readable());
  }
  if (!tombstone.abort_message().empty()) {
    output += std::format("Abort message: '{}'\n", tombstone.abort_message());
  }
  for (const auto& crash_detail : tombstone.crash_details()) {
    auto oct_encoded_name = oct_encode_non_printable(crash_detail.name());
    auto oct_encoded_data = oct_encode_non_printable(crash_detail.data());
    output += std::format("Extra crash detail: {}: '{}'\n", oct_encoded_name, oct_encoded_data);
  }
  return output;
}

std::string get_registers(Architecture arch, const Thread& thread) {
  static constexpr size_t column_count = 4;
  std::vector<std::pair<std::string, uint64_t>> current_row;
  std::vector<std::pair<std::string, uint64_t>> special_row;
  std::unordered_set<std::string_view> special_registers;

  int word_size = pointer_width(arch);

  switch (arch) {
    case Architecture::ARM32:
      special_registers = {"ip", "lr", "sp", "pc", "pst", "error_code"};
      break;

    case Architecture::ARM64:
      special_registers = {"ip", "lr", "sp", "pc", "pst", "esr", "vg"};
      break;

    case Architecture::RISCV64:
      special_registers = {"ra", "sp", "pc", "vlenb"};
      break;

    case Architecture::X86:
      special_registers = {"ebp", "esp", "eip", "err"};
      break;

    case Architecture::X86_64:
      special_registers = {"rbp", "rsp", "rip", "err"};
      break;

    default:
      return std::format("Unknown architecture {} printing thread registers\n",
                         static_cast<int>(arch));
  }

  std::string output;
  for (const auto& reg : thread.registers()) {
    auto row = &current_row;
    if (special_registers.contains(reg.name())) {
      row = &special_row;
    }

    row->emplace_back(reg.name(), reg.u64());
    if (current_row.size() == column_count) {
      output += print_register_row(word_size, current_row);
      current_row.clear();
    }
  }

  if (!current_row.empty()) {
    output += print_register_row(word_size, current_row);
  }

  if (special_row.size() > column_count) {
    std::vector<std::pair<std::string, uint64_t>> first_row(special_row.begin(),
                                                            special_row.begin() + column_count);
    std::vector<std::pair<std::string, uint64_t>> second_row(special_row.begin() + column_count,
                                                             special_row.end());
    output += print_register_row(word_size, first_row);
    output += print_register_row(word_size, second_row);
  } else {
    output += print_register_row(word_size, special_row);
  }

  return output;
}

std::string get_backtrace(const Tombstone& tombstone, SymbolizeCallbackType symbolize,
                          bool display_sp) {
  const auto& threads = tombstone.threads();
  auto main_thread_it = threads.find(tombstone.tid());
  if (main_thread_it == threads.end()) {
    return "";
  }
  return print_thread_backtrace(symbolize, tombstone, main_thread_it->second, display_sp);
}

std::string get_registers_stack(const Tombstone& tombstone) {
  const auto& threads = tombstone.threads();
  auto main_thread_it = threads.find(tombstone.tid());
  if (main_thread_it == threads.end()) {
    return "";
  }
  return print_thread_memory_dump(tombstone, main_thread_it->second);
}

std::string get_memory_maps(const Tombstone& tombstone) {
  return print_memory_maps(tombstone);
}

std::string get_logs(const Tombstone& tombstone, int tail) {
  std::string log_lines;
  for (const auto& buffer : tombstone.log_buffers()) {
    if (tail) {
      log_lines += std::format("--------- tail end of log {}\n", buffer.name());
    } else {
      log_lines += std::format("--------- log {}\n", buffer.name());
    }

    int begin = 0;
    if (tail != 0) {
      begin = std::max(0, static_cast<int>(buffer.logs().size()) - tail);
    }

    for (int i = begin; i < buffer.logs().size(); ++i) {
      const LogMessage& msg = buffer.logs(i);

      static constexpr std::string_view kPrioChars = "!.VDIWEFS";
      char priority =
          (msg.priority() < static_cast<int>(kPrioChars.size()) ? kPrioChars[msg.priority()] : '?');
      log_lines += std::format("{} {:5} {:5} {} {:<8}: {}\n", msg.timestamp(), msg.pid(), msg.tid(),
                               priority, msg.tag(), msg.message());
    }
  }
  return log_lines;
}

std::string print_open_files(const FD& fd) {
  std::string line = std::format("    fd {}: {} (", fd.fd(), fd.path());
  if (!fd.owner().empty()) {
    line += std::format("owned by {} 0x{:x}", fd.owner(), fd.tag());
  } else {
    line += "unowned";
  }
  line += ')';

  if (!fd.details().empty()) {
    line += " (" + fd.details() + ")";
  }
  return line + "\n";
}

// Section 4: Main Thread & Entry Points.
std::string get_main_thread_summary(SymbolizeCallbackType symbolize, const Tombstone& tombstone,
                                    const Thread& thread, bool display_sp) {
  std::string output;
  output += print_thread_header(tombstone, thread);

  const Signal& signal_info = tombstone.signal_info();
  std::string sender_desc;

  if (signal_info.has_sender()) {
    sender_desc =
        std::format(" from pid {}, uid {}", signal_info.sender_pid(), signal_info.sender_uid());
  }

  bool is_async_mte_crash = false;
  bool is_mte_crash = false;
  if (!tombstone.has_signal_info()) {
    output += "signal information missing\n";
  } else {
    std::string fault_addr_desc;
    if (signal_info.has_fault_address()) {
      fault_addr_desc = std::format("0x{:0>{}x}", signal_info.fault_address(),
                                    2 * pointer_width(tombstone.arch()));

      fault_addr_desc += get_read_write_desc(tombstone.arch(), thread);
    } else {
      fault_addr_desc = "--------";
    }

    output += std::format("signal {} ({}), code {} ({}{}), fault addr {}\n", signal_info.number(),
                          signal_info.name(), signal_info.code(), signal_info.code_name(),
                          sender_desc, fault_addr_desc);
    is_async_mte_crash = signal_info.number() == SIGSEGV && signal_info.code() == SEGV_MTEAERR;
    is_mte_crash = is_async_mte_crash ||
                   (signal_info.number() == SIGSEGV && signal_info.code() == SEGV_MTESERR);
  }

  if (tombstone.causes_size() == 1) {
    output += std::format("Cause: {}\n", tombstone.causes(0).human_readable());
  }

  if (!tombstone.abort_message().empty()) {
    output += std::format("Abort message: '{}'\n", tombstone.abort_message());
  }

  for (const auto& crash_detail : tombstone.crash_details()) {
    auto oct_encoded_name = oct_encode_non_printable(crash_detail.name());
    auto oct_encoded_data = oct_encode_non_printable(crash_detail.data());
    output += std::format("Extra crash detail: {}: '{}'\n", oct_encoded_name, oct_encoded_data);
  }

  output += "\n" + get_registers(tombstone.arch(), thread) + "\n";
  if (is_async_mte_crash) {
    output += "Note: This crash is a delayed async MTE crash. Memory corruption has occurred\n";
    output += "      in this process. The stack trace below is the first system call or context\n";
    output += "      switch that was executed after the memory corruption happened.\n";
  }

  output += print_thread_backtrace(symbolize, tombstone, thread, display_sp);

  if (!display_sp) {
    output += "\n";
    output += "Note: To display stack pointer information, use the pbtombstone tool:\n";
    output += "        pbtombstone --display-sp tombstone_XX.pb\n";
  }

  if (tombstone.causes_size() > 1) {
    output += "\n";
    output +=
        ("Note: multiple potential causes for this crash were detected, listing them in decreasing "
         "order of likelihood.\n");
    output += "\n";
  }

  if (tombstone.has_stack_history_buffer()) {
    for (const StackHistoryBufferEntry& shbe : tombstone.stack_history_buffer().entries()) {
      std::string stack_record_str =
          std::format("stack_record fp:0x{:x} tag:0x{:x} pc:{}+0x{:x}", shbe.fp(), shbe.tag(),
                      shbe.addr().file_name(), shbe.addr().rel_pc());
      if (!shbe.addr().build_id().empty()) {
        stack_record_str += std::format(" (BuildId: {})", shbe.addr().build_id());
      }

      output += stack_record_str + "\n";
    }
  }

  for (const Cause& cause : tombstone.causes()) {
    if (tombstone.causes_size() > 1) {
      output += "\n";
      output += std::format("Cause: {}\n", cause.human_readable());
    }

    if (cause.has_memory_error() && cause.memory_error().has_heap()) {
      const HeapObject& heap_object = cause.memory_error().heap();

      if (heap_object.deallocation_backtrace_size() != 0) {
        output += "\n";
        output += std::format("deallocated by thread {}:\n", heap_object.deallocation_tid());
        output +=
            print_backtrace(symbolize, tombstone, heap_object.deallocation_backtrace(), display_sp);
      }

      if (heap_object.allocation_backtrace_size() != 0) {
        output += "\n";
        output += std::format("allocated by thread {}:\n", heap_object.allocation_tid());
        output +=
            print_backtrace(symbolize, tombstone, heap_object.allocation_backtrace(), display_sp);
      }
    }
  }

  if (is_mte_crash) {
    output += "\n";
    output +=
        "Learn more about MTE reports: "
        "https://source.android.com/docs/security/test/memory-safety/mte-reports\n";
  }
  return output;
}

std::string get_main_thread_details(const Tombstone& tombstone, const Thread& thread) {
  std::string output;
  std::string tag_dump = print_tag_dump(tombstone);
  if (!tag_dump.empty()) {
    output += tag_dump + "\n";
  }

  std::string memory_dump = print_thread_memory_dump(tombstone, thread);
  if (!memory_dump.empty()) {
    output += memory_dump + "\n";
  }

  if (!tombstone.memory_mappings().empty()) {
    output += "\n";
    output += print_memory_maps(tombstone);
  }
  return output;
}

std::string print_guest_thread(SymbolizeCallbackType symbolize, const Tombstone& tombstone,
                               const Thread& guest_thread, pid_t tid, bool display_sp) {
  std::string output;
  output += ("--- --- --- --- --- --- --- --- --- --- --- --- --- --- --- ---\n");
  output += std::format("Guest thread information for tid: {}\n", tid);
  output += get_registers(tombstone.guest_arch(), guest_thread);

  output += "\n";
  output += std::format("{} total frames\n", guest_thread.current_backtrace().size());
  output += "backtrace:\n";
  output += print_backtrace(symbolize, tombstone, guest_thread.current_backtrace(), display_sp);

  return output + "\n" + print_thread_memory_dump(tombstone, guest_thread);
}

std::string get_text(const Tombstone& tombstone, SymbolizeCallbackType symbolize, bool display_sp) {
  std::string output = "*** *** *** *** *** *** *** *** *** *** *** *** *** *** *** ***\n";
  output += get_header(tombstone);

  // Process header
  const auto& threads = tombstone.threads();
  auto main_thread_it = threads.find(tombstone.tid());
  if (main_thread_it == threads.end()) {
    return output.append("failed to find entry for main thread in tombstone\n");
  }

  const auto& main_thread = main_thread_it->second;

  output += print_main_thread(symbolize, tombstone, main_thread, display_sp);
  output += get_logs(tombstone, 50) + "\n";

  const auto& guest_threads = tombstone.guest_threads();
  auto main_guest_thread_it = guest_threads.find(tombstone.tid());
  if (main_guest_thread_it != guest_threads.end()) {
    output += print_guest_thread(symbolize, tombstone, main_guest_thread_it->second,
                                 tombstone.tid(), display_sp);
  }

  // protobuf's map is unordered, so sort the keys first.
  std::set<pid_t> thread_ids;
  for (const auto& [tid, _] : threads) {
    if (tid != tombstone.tid()) {
      thread_ids.insert(tid);
    }
  }

  for (const auto& tid : thread_ids) {
    output += "--- --- --- --- --- --- --- --- --- --- --- --- --- --- --- ---\n";
    output += print_thread(symbolize, tombstone, threads.find(tid)->second, display_sp);
    auto guest_thread_it = guest_threads.find(tid);
    if (guest_thread_it != guest_threads.end()) {
      output += print_guest_thread(symbolize, tombstone, guest_thread_it->second, tid, display_sp);
    }
  }

  if (tombstone.open_fds().size() > 0) {
    output += "\nopen files:\n";
    for (const auto& fd : tombstone.open_fds()) {
      output += print_open_files(fd);
    }
  }

  output += get_logs(tombstone, 0);

  return output;
}

}  // namespace tombstone_proto_to_text

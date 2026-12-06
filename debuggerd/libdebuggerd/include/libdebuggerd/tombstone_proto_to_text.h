/*
 * Copyright (C) 2024 The Android Open Source Project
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

#pragma once

#include <unistd.h>

#include <functional>
#include <string>

class BacktraceFrame;
class FD;
class Tombstone;
class Thread;
enum Architecture : int;

namespace tombstone_proto_to_text {
// Returns the full text of the tombstone in string format.
std::string get_text(const Tombstone& tombstone,
                     std::function<std::string(const BacktraceFrame& frame)> symbolize,
                     bool display_sp = false);

// The following functions are used to print specific sections of the tombstone.
std::string get_header(const Tombstone& tombstone);
std::string get_signal_info(const Tombstone& tombstone);
std::string get_registers(Architecture arch, const Thread& thread);
std::string get_backtrace(const Tombstone& tombstone,
                          std::function<std::string(const BacktraceFrame& frame)> symbolize,
                          bool display_sp = false);
std::string get_registers_stack(const Tombstone& tombstone);
std::string get_memory_maps(const Tombstone& tombstone);
std::string get_open_files(const Tombstone& tombstone);
std::string print_open_files(const FD& fd);
std::string get_logs(const Tombstone& tombstone, int tail = 0);

std::string get_main_thread_summary(
    std::function<std::string(const BacktraceFrame& frame)> symbolize, const Tombstone& tombstone,
    const Thread& thread, bool display_sp = false);
std::string get_main_thread_details(const Tombstone& tombstone, const Thread& thread);
std::string print_thread(std::function<std::string(const BacktraceFrame& frame)> symbolize,
                         const Tombstone& tombstone, const Thread& thread, bool display_sp = false);
std::string print_guest_thread(std::function<std::string(const BacktraceFrame& frame)> symbolize,
                               const Tombstone& tombstone, const Thread& guest_thread, pid_t tid,
                               bool display_sp = false);
}  // namespace tombstone_proto_to_text
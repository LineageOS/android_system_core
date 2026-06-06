/*
 * Copyright (C) 2012-2014 The Android Open Source Project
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

#define LOG_TAG "DEBUG"

#include "libdebuggerd/tombstone.h"
#include "libdebuggerd/tombstone_proto_to_text.h"

#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <unordered_map>

#include <android-base/file.h>
#include <android-base/unique_fd.h>
#include <android/log.h>
#include <async_safe/log.h>
#include <log/log.h>
#include <unwindstack/AndroidUnwinder.h>
#include <unwindstack/Error.h>
#include <unwindstack/Regs.h>

#include "debuggerd/handler.h"
#include "libdebuggerd/backtrace.h"
#include "libdebuggerd/open_files_list.h"
#include "libdebuggerd/utility.h"
#include "util.h"

#include "tombstone.pb.h"

using android::base::unique_fd;

using namespace std::literals::string_literals;

void engrave_tombstone_ucontext(int tombstone_fd, int proto_fd,
                                const debugger_process_info* debugger_process_info,
                                siginfo_t* siginfo, ucontext_t* ucontext) {
  pid_t uid = getuid();
  pid_t pid = getpid();
  pid_t ppid = getppid();
  pid_t target_tid = gettid();

  log_t log;
  log.current_tid = target_tid;
  log.crashed_tid = target_tid;
  log.tfd = tombstone_fd;
  log.amfd_data = nullptr;

  std::string thread_name = get_thread_name(target_tid);
  std::string executable_name = get_executable_name(target_tid);
  std::vector<std::string> command_line = get_command_line(pid);

  std::unique_ptr<unwindstack::Regs> regs(
      unwindstack::Regs::CreateFromUcontext(unwindstack::Regs::CurrentArch(), ucontext));

  std::string selinux_label;
  android::base::ReadFileToString("/proc/self/attr/current", &selinux_label);

  std::map<pid_t, ThreadInfo> threads;
  threads[target_tid] = ThreadInfo{
      .registers = std::move(regs),
      .uid = uid,
      .tid = target_tid,
      .thread_name = std::move(thread_name),
      .pid = pid,
      .ppid = ppid,
      .executable_name = std::move(executable_name),
      .command_line = std::move(command_line),
      .selinux_label = std::move(selinux_label),
      .siginfo = siginfo,
      .signo = siginfo->si_signo,
  // Only supported on aarch64 for now.
#if defined(__aarch64__)
      .tagged_addr_ctrl = prctl(PR_GET_TAGGED_ADDR_CTRL, 0, 0, 0, 0),
      .pac_enabled_keys = prctl(PR_PAC_GET_ENABLED_KEYS, 0, 0, 0, 0),
#endif
  };
  const ThreadInfo& thread = threads[pid];
  if (!iterate_tids(pid, [&threads, &thread, &target_tid](pid_t tid) {
        if (target_tid == tid) {
          return;
        }
        threads[tid] = ThreadInfo{
            .uid = thread.uid,
            .tid = tid,
            .pid = thread.pid,
            .ppid = thread.ppid,
            .command_line = thread.command_line,
            .thread_name = get_thread_name(tid),
            .tagged_addr_ctrl = thread.tagged_addr_ctrl,
            .pac_enabled_keys = thread.pac_enabled_keys,
        };
      })) {
    async_safe_format_log(ANDROID_LOG_ERROR, LOG_TAG, "failed to open /proc/%d/task: %s", pid,
                          strerror(errno));
  }

  // Do not use the thread cache here because it will call pthread_key_create
  // which doesn't work in linker code. See b/189803009.
  // Use a normal cached object because the thread is stopped, and there
  // is no chance of data changing between reads.
  auto process_memory = unwindstack::Memory::CreateProcessMemoryCached(getpid());
  unwindstack::AndroidLocalUnwinder unwinder(process_memory);
  unwindstack::ErrorData error;
  if (!unwinder.Initialize(error)) {
    async_safe_format_log(ANDROID_LOG_ERROR, LOG_TAG, "failed to init unwinder object: %s",
                          unwindstack::GetErrorCodeString(error.code));
    return;
  }

  ProcessInfo process_info;
  process_info.abort_msg_address = reinterpret_cast<uintptr_t>(debugger_process_info->abort_msg);
  process_info.fdsan_table_address =
      reinterpret_cast<uintptr_t>(debugger_process_info->fdsan_table);
  process_info.crash_detail_page =
      reinterpret_cast<uintptr_t>(debugger_process_info->crash_detail_page);

  process_info.gwp_asan_state = reinterpret_cast<uintptr_t>(debugger_process_info->gwp_asan_state);
  process_info.gwp_asan_metadata =
      reinterpret_cast<uintptr_t>(debugger_process_info->gwp_asan_metadata);

  process_info.scudo_region_info =
      reinterpret_cast<uintptr_t>(debugger_process_info->scudo_region_info);
  process_info.scudo_ring_buffer =
      reinterpret_cast<uintptr_t>(debugger_process_info->scudo_ring_buffer);
  process_info.scudo_ring_buffer_size = debugger_process_info->scudo_ring_buffer_size;
  process_info.scudo_stack_depot =
      reinterpret_cast<uintptr_t>(debugger_process_info->scudo_stack_depot);
  process_info.scudo_stack_depot_size = debugger_process_info->scudo_stack_depot_size;

  if (signal_has_si_addr(siginfo)) {
    process_info.has_fault_address = true;
    process_info.maybe_tagged_fault_address = reinterpret_cast<uintptr_t>(siginfo->si_addr);
    process_info.untagged_fault_address = untag_address(process_info.maybe_tagged_fault_address);
  }

  std::unordered_map<uint64_t, std::string> vmflags;
  get_vmflags(target_tid, vmflags);
  engrave_tombstone(unique_fd(dup(tombstone_fd)), unique_fd(dup(proto_fd)), &unwinder, vmflags,
                    threads, target_tid, process_info, nullptr, nullptr);
}

void engrave_tombstone(unique_fd output_fd, unique_fd proto_fd,
                       unwindstack::AndroidUnwinder* unwinder,
                       const std::unordered_map<uint64_t, std::string>& vmflags,
                       const std::map<pid_t, ThreadInfo>& threads, pid_t target_thread,
                       const ProcessInfo& process_info, OpenFilesList* open_files,
                       std::string* amfd_data, const Architecture* guest_arch,
                       unwindstack::AndroidUnwinder* guest_unwinder) {
  // Don't copy log messages to tombstone unless this is a development device.
  Tombstone tombstone;
  engrave_tombstone_proto(&tombstone, unwinder, vmflags, threads, target_thread, process_info,
                          open_files, guest_arch, guest_unwinder);

  if (proto_fd != -1) {
    if (!tombstone.SerializeToFileDescriptor(proto_fd.get())) {
      async_safe_format_log(ANDROID_LOG_ERROR, LOG_TAG, "failed to write proto tombstone: %s",
                            strerror(errno));
    }
  }

  log_t log;
  log.current_tid = target_thread;
  log.crashed_tid = target_thread;
  log.tfd = output_fd.get();
  log.amfd_data = amfd_data;

  auto symbolize = [](const BacktraceFrame&) { return std::string(); };
  bool display_sp = false;

  _LOG(&log, logtype::HEADER, "*** *** *** *** *** *** *** *** *** *** *** *** *** *** *** ***\n");
  _LOG(&log, logtype::HEADER, "%s", tombstone_proto_to_text::get_header(tombstone).c_str());

  const auto& log_threads = tombstone.threads();
  auto log_main_thread_it = log_threads.find(tombstone.tid());
  if (log_main_thread_it == log_threads.end()) {
    _LOG(&log, logtype::HEADER, "failed to find entry for main thread in tombstone");
    return;
  }

  const auto& main_thread = log_main_thread_it->second;
  auto thread_summary = tombstone_proto_to_text::get_main_thread_summary(symbolize, tombstone,
                                                                         main_thread, display_sp);
  _LOG(&log, logtype::HEADER, "%s", thread_summary.c_str());
  _LOG(&log, logtype::LOGS, "%s", tombstone_proto_to_text::get_logs(tombstone, 50).c_str());
  _LOG(&log, logtype::LOGS, "%s",
       tombstone_proto_to_text::get_main_thread_details(tombstone, main_thread).c_str());

  const auto& guest_threads = tombstone.guest_threads();
  auto main_guest_thread_it = guest_threads.find(tombstone.tid());
  if (main_guest_thread_it != guest_threads.end()) {
    auto guest_thread = tombstone_proto_to_text::print_guest_thread(
        symbolize, tombstone, main_guest_thread_it->second, tombstone.tid(), display_sp);
    _LOG(&log, logtype::HEADER, "%s", guest_thread.c_str());
  }

  std::set<pid_t> thread_ids;
  for (const auto& [tid, _] : log_threads) {
    if (tid != tombstone.tid()) thread_ids.insert(tid);
  }

  for (const auto& tid : thread_ids) {
    _LOG(&log, logtype::LOGS, "--- --- --- --- --- --- --- --- --- --- --- --- --- --- --- ---\n");
    _LOG(&log, logtype::LOGS, "%s",
         tombstone_proto_to_text::print_thread(symbolize, tombstone, log_threads.find(tid)->second,
                                               display_sp)
             .c_str());
    auto guest_thread_it = guest_threads.find(tid);
    if (guest_thread_it != guest_threads.end()) {
      _LOG(&log, logtype::LOGS, "%s",
           tombstone_proto_to_text::print_guest_thread(symbolize, tombstone,
                                                       guest_thread_it->second, tid, display_sp)
               .c_str());
    }
  }

  if (tombstone.open_fds().size() > 0) {
    _LOG(&log, logtype::LOGS, "\nopen files:\n");
    for (const auto& fd : tombstone.open_fds()) {
      _LOG(&log, logtype::LOGS, "%s", tombstone_proto_to_text::print_open_files(fd).c_str());
    }
  }

  _LOG(&log, logtype::LOGS, "%s", tombstone_proto_to_text::get_logs(tombstone).c_str());
}

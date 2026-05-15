/*
 * Copyright (C) 2021 The Android Open Source Project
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

#include <gtest/gtest.h>
#include <sys/prctl.h>

#include <string>

#include <android-base/strings.h>
#include <android-base/test_utils.h>

#include "libdebuggerd/tombstone.h"
#include "libdebuggerd/tombstone_proto_to_text.h"
#include "tombstone.pb.h"

class TombstoneProtoToTextTest : public ::testing::Test {
 public:
  void SetUp() {
    tombstone_.reset(new Tombstone);

    tombstone_->set_arch(Architecture::ARM64);
    tombstone_->set_build_fingerprint("Test fingerprint");
    tombstone_->set_timestamp("1970-01-01 00:00:00");
    tombstone_->set_pid(100);
    tombstone_->set_ppid(99);
    tombstone_->set_tid(100);
    tombstone_->set_uid(0);
    tombstone_->set_selinux_label("none");

    Signal signal;
    signal.set_number(SIGSEGV);
    signal.set_name("SIGSEGV");
    signal.set_code(0);
    signal.set_code_name("none");

    *tombstone_->mutable_signal_info() = signal;

    Thread thread;
    thread.set_id(100);
    thread.set_name("main");
    thread.set_tagged_addr_ctrl(0);
    thread.set_pac_enabled_keys(0);

    auto& threads = *tombstone_->mutable_threads();
    threads[100] = thread;
    main_thread_ = &threads[100];
  }

  void ProtoToString(bool display_sp = false) {
    text_ = "";
    auto symbolize = [](const BacktraceFrame& frame) {
      return "SYMBOLIZE " + frame.build_id() + " " + std::to_string(frame.pc()) + "\n";
    };
    text_ = tombstone_proto_to_text::get_text(*tombstone_, symbolize, display_sp);
  }

  void AddMemoryDump(const std::string& name, uint64_t begin_address, uint64_t end_address,
                     const std::vector<uint64_t>& words) {
    auto* map = tombstone_->add_memory_mappings();
    map->set_begin_address(begin_address);
    map->set_end_address(end_address);
    map->set_mapping_name(name);

    auto* mem = main_thread_->add_memory_dump();
    mem->set_register_name("r0");
    mem->set_mapping_name(name);
    mem->set_begin_address(begin_address);

    std::string memory_data;
    for (uint64_t word : words) {
      memory_data.append(reinterpret_cast<const char*>(&word), sizeof(word));
    }
    mem->set_memory(memory_data);
  }

  void AddRegister(const std::string& name, uint64_t value) {
    auto* reg = main_thread_->add_registers();
    reg->set_name(name);
    reg->set_u64(value);
  }

  Thread* main_thread_;
  std::string text_;
  std::unique_ptr<Tombstone> tombstone_;
};

TEST_F(TombstoneProtoToTextTest, tagged_addr_ctrl) {
  main_thread_->set_tagged_addr_ctrl(0);
  ProtoToString();
  EXPECT_MATCH(text_, "tagged_addr_ctrl: 0000000000000000\\n");

  main_thread_->set_tagged_addr_ctrl(PR_TAGGED_ADDR_ENABLE);
  ProtoToString();
  EXPECT_MATCH(text_, "tagged_addr_ctrl: 0000000000000001 \\(PR_TAGGED_ADDR_ENABLE\\)\\n");

  main_thread_->set_tagged_addr_ctrl(PR_TAGGED_ADDR_ENABLE | PR_MTE_TCF_SYNC |
                                     (0xfffe << PR_MTE_TAG_SHIFT));
  ProtoToString();
  EXPECT_MATCH(text_,
               "tagged_addr_ctrl: 000000000007fff3 \\(PR_TAGGED_ADDR_ENABLE, PR_MTE_TCF_SYNC, "
               "mask 0xfffe\\)\\n");

  main_thread_->set_tagged_addr_ctrl(0xf0000000 | PR_TAGGED_ADDR_ENABLE | PR_MTE_TCF_SYNC |
                                     PR_MTE_TCF_ASYNC | (0xfffe << PR_MTE_TAG_SHIFT));
  ProtoToString();
  EXPECT_MATCH(text_,
               "tagged_addr_ctrl: 00000000f007fff7 \\(PR_TAGGED_ADDR_ENABLE, PR_MTE_TCF_SYNC, "
               "PR_MTE_TCF_ASYNC, mask 0xfffe, unknown 0xf0000000\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, pac_enabled_keys) {
  main_thread_->set_pac_enabled_keys(0);
  ProtoToString();
  EXPECT_MATCH(text_, "pac_enabled_keys: 0000000000000000\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY);
  ProtoToString();
  EXPECT_MATCH(text_, "pac_enabled_keys: 0000000000000001 \\(PR_PAC_APIAKEY\\)\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY | PR_PAC_APDBKEY);
  ProtoToString();
  EXPECT_MATCH(text_, "pac_enabled_keys: 0000000000000009 \\(PR_PAC_APIAKEY, PR_PAC_APDBKEY\\)\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY | PR_PAC_APDBKEY | 0x1000);
  ProtoToString();
  EXPECT_MATCH(text_,
               "pac_enabled_keys: 0000000000001009 \\(PR_PAC_APIAKEY, PR_PAC_APDBKEY, unknown "
               "0x1000\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, crash_detail_string) {
  auto* crash_detail = tombstone_->add_crash_details();
  crash_detail->set_name("CRASH_DETAIL_NAME");
  crash_detail->set_data("crash_detail_value");
  ProtoToString();
  EXPECT_MATCH(text_, "(CRASH_DETAIL_NAME: 'crash_detail_value')");
}

TEST_F(TombstoneProtoToTextTest, crash_detail_bytes) {
  auto* crash_detail = tombstone_->add_crash_details();
  crash_detail->set_name("CRASH_DETAIL_NAME");
  crash_detail->set_data("helloworld\1\255\3");
  ProtoToString();
  EXPECT_MATCH(text_, R"(CRASH_DETAIL_NAME: 'helloworld\\1\\255\\3')");
}

TEST_F(TombstoneProtoToTextTest, stack_record) {
  auto* cause = tombstone_->add_causes();
  cause->set_human_readable("stack tag-mismatch on thread 123");
  auto* stack = tombstone_->mutable_stack_history_buffer();
  stack->set_tid(123);
  {
    auto* shb_entry = stack->add_entries();
    shb_entry->set_fp(0x1);
    shb_entry->set_tag(0xb);
    auto* addr = shb_entry->mutable_addr();
    addr->set_rel_pc(0x567);
    addr->set_file_name("foo.so");
    addr->set_build_id("ABC123");
  }
  {
    auto* shb_entry = stack->add_entries();
    shb_entry->set_fp(0x2);
    shb_entry->set_tag(0xc);
    auto* addr = shb_entry->mutable_addr();
    addr->set_rel_pc(0x678);
    addr->set_file_name("bar.so");
  }
  ProtoToString();
  EXPECT_MATCH(text_, "stack tag-mismatch on thread 123");
  EXPECT_MATCH(text_, "stack_record fp:0x1 tag:0xb pc:foo\\.so\\+0x567 \\(BuildId: ABC123\\)");
  EXPECT_MATCH(text_, "stack_record fp:0x2 tag:0xc pc:bar\\.so\\+0x678");
}

TEST_F(TombstoneProtoToTextTest, symbolize) {
  BacktraceFrame* frame = main_thread_->add_current_backtrace();
  frame->set_pc(12345);
  frame->set_build_id("0123456789abcdef");
  ProtoToString();
  EXPECT_MATCH(text_, "\\(BuildId: 0123456789abcdef\\)\\nSYMBOLIZE 0123456789abcdef 12345\\n");
}

TEST_F(TombstoneProtoToTextTest, uid) {
  ProtoToString();
  EXPECT_MATCH(text_, "\\nuid: 0\\n");
}

TEST_F(TombstoneProtoToTextTest, Backtrace_NoDisplaySp) {
  // Verifies that with display_sp = false, the stack pointer is not printed.
  BacktraceFrame* frame = main_thread_->add_current_backtrace();
  frame->set_rel_pc(0x1000);
  frame->set_sp(0x2000);
  frame->set_file_name("test.so");

  ProtoToString(false);

  EXPECT_MATCH(text_, "      #00 pc 0000000000001000  test.so");
  EXPECT_EQ(std::string::npos, text_.find(" sp "));
}

TEST_F(TombstoneProtoToTextTest, Backtrace_DisplaySp) {
  // Scenario 1: A single frame in the backtrace.
  // It should print the 'sp' value without any additional map info,
  // as there's no next frame to compare against.
  BacktraceFrame* frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(text_, "      #00 pc 0000000000001000 sp 0000000000002000  test.so");
  main_thread_->clear_current_backtrace();

  // Scenario 2: Two frames, but no memory maps defined.
  // Should indicate that the map for the 'sp' is unknown.
  frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");
  BacktraceFrame* frame2 = main_thread_->add_current_backtrace();
  frame2->set_rel_pc(0x1010);
  frame2->set_sp(0x2010);
  frame2->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(text_,
               "      #00 pc 0000000000001000 sp 0000000000002000\\(unknown map\\)  test.so");
  main_thread_->clear_current_backtrace();

  // Scenario 3: Two frames where 'sp' and the next 'sp' are in the same readable/writable map.
  // Should print the stack frame size.
  auto* map = tombstone_->add_memory_mappings();
  map->set_begin_address(0x2000);
  map->set_end_address(0x3000);
  map->set_read(true);
  map->set_write(true);

  frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");
  frame2 = main_thread_->add_current_backtrace();
  frame2->set_rel_pc(0x1010);
  frame2->set_sp(0x2010);
  frame2->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(text_, "      #00 pc 0000000000001000 sp 0000000000002000\\+16  test.so");

  // Scenario 4: Same as above, but with sp > next_sp.
  frame1->set_sp(0x2010);
  frame2->set_sp(0x2000);
  ProtoToString(true);
  EXPECT_MATCH(text_, "      #00 pc 0000000000001000 sp 0000000000002010\\+16  test.so");
  main_thread_->clear_current_backtrace();
  tombstone_->clear_memory_mappings();

  // Scenario 5: Two frames where 'sp' and next 'sp' are in different maps.
  // Should indicate a new map.
  auto* map1 = tombstone_->add_memory_mappings();
  map1->set_begin_address(0x2000);
  map1->set_end_address(0x3000);
  map1->set_read(true);
  map1->set_write(true);
  auto* map2 = tombstone_->add_memory_mappings();
  map2->set_begin_address(0x4000);
  map2->set_end_address(0x5000);
  map2->set_read(true);
  map2->set_write(true);

  frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");
  frame2 = main_thread_->add_current_backtrace();
  frame2->set_rel_pc(0x1010);
  frame2->set_sp(0x4000);
  frame2->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(text_, "      #00 pc 0000000000001000 sp 0000000000002000\\(new map\\)  test.so");
  main_thread_->clear_current_backtrace();
  tombstone_->clear_memory_mappings();

  // Scenario 6: Two frames, 'sp' is in a map that is not read-write.
  map1 = tombstone_->add_memory_mappings();
  map1->set_begin_address(0x2000);
  map1->set_end_address(0x3000);
  map1->set_read(true);
  map1->set_write(false);

  frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");
  frame2 = main_thread_->add_current_backtrace();
  frame2->set_rel_pc(0x1010);
  frame2->set_sp(0x2010);
  frame2->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(
      text_, "      #00 pc 0000000000001000 sp 0000000000002000\\+16\\(map is not rw\\)  test.so");
  main_thread_->clear_current_backtrace();
  tombstone_->clear_memory_mappings();

  // Scenario 7: Two frames, 'sp' is in a non-read-write map, and next 'sp' is in a new map.
  map1 = tombstone_->add_memory_mappings();
  map1->set_begin_address(0x2000);
  map1->set_end_address(0x3000);
  map1->set_read(false);
  map1->set_write(true);
  map2 = tombstone_->add_memory_mappings();
  map2->set_begin_address(0x4000);
  map2->set_end_address(0x5000);

  frame1 = main_thread_->add_current_backtrace();
  frame1->set_rel_pc(0x1000);
  frame1->set_sp(0x2000);
  frame1->set_file_name("test.so");
  frame2 = main_thread_->add_current_backtrace();
  frame2->set_rel_pc(0x1010);
  frame2->set_sp(0x4000);
  frame2->set_file_name("test.so");

  ProtoToString(true);
  EXPECT_MATCH(text_,
               "      #00 pc 0000000000001000 sp 0000000000002000\\(new map is not rw\\)  test.so");
}

TEST_F(TombstoneProtoToTextTest, DisplaySpNote) {
  // Verifies that the note to use pbtombstone is shown when display_sp is false.
  ProtoToString(false);
  EXPECT_MATCH(text_, "Note: To display stack pointer information, use the pbtombstone tool:");
  EXPECT_MATCH(text_, "pbtombstone --display-sp tombstone_XX.pb");

  // Verifies that the note is not shown when display_sp is true.
  ProtoToString(true);
  EXPECT_EQ(std::string::npos, text_.find("Note: To display stack pointer information"));
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mapping_name_pos_1) {
  // Verify that memory dumping with a value in a map in the first position is displayed properly.
  AddMemoryDump("/lib/fake.so", 0x1000, 0x2000, {0x1000, 0x0});

  ProtoToString();

  // Verify that the mapping name is printed alongside the memory dump.
  // (sp) 000000000000001000 000000000000000000 ... [ /lib/fake.so, XXX ]
  EXPECT_MATCH(text_, R"(.*memory near r0 \(/lib/fake\.so\):)"
                      R"(\n\s+([0-9a-f]{16}\s+){3}\.{16}\s+\[ /lib/fake\.so,\s*XXX\s*\])");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mapping_name_pos_2) {
  // Verify that memory dumping with a value in a map in the second position is displayed properly.
  AddMemoryDump("/lib/fake.so", 0x1000, 0x2000, {0x0, 0x1000});

  ProtoToString();

  // Verify that the mapping name is printed alongside the memory dump.
  // (sp) 000000000000000000 000000000000001000 ... [ XXX, /lib/fake.so ]
  EXPECT_MATCH(text_, R"(    ([0-9a-f]{16}\s+){3}\.{16}\s+\[\s*XXX,\s*/lib/fake\.so\s*\])");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mapping_name_both) {
  // Verify that memory dumping with a values in a map in both positions is displayed properly.
  AddMemoryDump("/lib/fake.so", 0x1000, 0x2000, {0x1000, 0x1000});

  ProtoToString();

  // Verify that the mapping name is printed alongside the memory dump.
  // (sp) 000000000000001000 000000000000001000 ... [ /lib/fake.so , /lib/fake.so ]
  EXPECT_MATCH(text_,
               R"(.*memory near r0 \(/lib/fake\.so\):)"
               R"(\n\s+([0-9a-f]{16}\s+){3}\.{16}\s+\[\s*/lib/fake\.so,\s*/lib/fake\.so\s*\])");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mapping_name_none) {
  // Verify that memory dumping with a value when map did not find a name for either position.
  AddMemoryDump("/lib/fake.so", 0x1000, 0x2000, {0x0000, 0x0000});

  ProtoToString();

  // Verify that the mapping name is printed alongside the memory dump.
  // (sp) 000000000000001000 000000000000001000 ... [ XXX , XXX ]
  EXPECT_MATCH(text_, R"(.*memory near r0 \(/lib/fake\.so\):)"
                      R"(\n\s+([0-9a-f]{16}\s+){3}\.{16}\s+\[\s*XXX,\s*XXX\s*\])");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mapping_name_anonyous) {
  // Verify that memory dumping with a value in a map with an anonyous name is displayed properly.
  AddMemoryDump("", 0x1000, 0x2000, {0x1000, 0x0000});

  ProtoToString();

  // Verify that the mapping name is printed alongside the memory dump.
  // (sp) 000000000000001000 000000000000001000 ... [ anonyous_0000000000001000, XXX ]
  EXPECT_MATCH(text_,
               R"(.*memory near r0:)"
               R"(\n\s+([0-9a-f]{16}\s+){3}\.{16}\s+\[\s*anonyous_0000000000001000,\s*XXX\s*\])");
}

TEST_F(TombstoneProtoToTextTest, get_registers_arm64) {
  tombstone_->set_arch(Architecture::ARM64);

  // Normal registers (5 of them, should print in 2 rows: 4 + 1)
  AddRegister("x0", 0x0);
  AddRegister("x1", 0x1);
  AddRegister("x2", 0x2);
  AddRegister("x3", 0x3);
  AddRegister("x4", 0x4);

  // Special registers (7 of them, should print in 2 rows: 4 + 3)
  AddRegister("ip", 0x10);
  AddRegister("lr", 0x11);
  AddRegister("sp", 0x12);
  AddRegister("pc", 0x13);
  AddRegister("pst", 0x14);
  AddRegister("esr", 0x15);
  AddRegister("vg", 0x16);

  std::string result = tombstone_proto_to_text::get_registers(Architecture::ARM64, *main_thread_);

  // Verify normal registers row 1 (x0-x3)
  EXPECT_MATCH(result,
               "    x0  0000000000000000  x1  0000000000000001  x2  0000000000000002  x3  "
               "0000000000000003\\n");
  // Verify normal registers row 2 (x4)
  EXPECT_MATCH(result, "    x4  0000000000000004\\n");

  // Verify special registers row 1 (ip, lr, sp, pc)
  EXPECT_MATCH(result,
               "    ip  0000000000000010  lr  0000000000000011  sp  0000000000000012  pc  "
               "0000000000000013\\n");
  // Verify special registers row 2 (pst, esr, vg)
  EXPECT_MATCH(result, "    pst 0000000000000014  esr 0000000000000015  vg  0000000000000016\\n");
}

TEST_F(TombstoneProtoToTextTest, get_registers_arm32) {
  tombstone_->set_arch(Architecture::ARM32);

  // Normal registers (5 of them, word size 4, 2 rows: 4 + 1)
  AddRegister("r0", 0x0);
  AddRegister("r1", 0x1);
  AddRegister("r2", 0x2);
  AddRegister("r3", 0x3);
  AddRegister("r4", 0x4);

  // Special registers (6 of them, 2 rows: 4 + 2)
  AddRegister("ip", 0x10);
  AddRegister("lr", 0x11);
  AddRegister("sp", 0x12);
  AddRegister("pc", 0x13);
  AddRegister("pst", 0x14);
  AddRegister("error_code", 0x15);

  std::string result = tombstone_proto_to_text::get_registers(Architecture::ARM32, *main_thread_);

  // Verify normal registers row 1 (r0-r3)
  EXPECT_MATCH(result, "    r0  00000000  r1  00000001  r2  00000002  r3  00000003\\n");
  // Verify normal registers row 2 (r4)
  EXPECT_MATCH(result, "    r4  00000004\\n");

  // Verify special registers row 1 (ip, lr, sp, pc)
  EXPECT_MATCH(result, "    ip  00000010  lr  00000011  sp  00000012  pc  00000013\\n");
  // Verify special registers row 2 (pst, error_code)
  EXPECT_MATCH(result, "    pst 00000014  error_code 00000015\\n");
}

TEST_F(TombstoneProtoToTextTest, get_registers_riscv64) {
  tombstone_->set_arch(Architecture::RISCV64);

  AddRegister("x1", 0x1);
  AddRegister("x2", 0x2);

  AddRegister("ra", 0x10);
  AddRegister("sp", 0x11);
  AddRegister("pc", 0x12);
  AddRegister("vlenb", 0x13);

  std::string result = tombstone_proto_to_text::get_registers(Architecture::RISCV64, *main_thread_);

  EXPECT_MATCH(result, "    x1  0000000000000001  x2  0000000000000002\\n");
  // Special registers (4 of them, should print in 1 row)
  EXPECT_MATCH(result,
               "    ra  0000000000000010  sp  0000000000000011  pc  0000000000000012  vlenb "
               "0000000000000013\\n");
}

TEST_F(TombstoneProtoToTextTest, get_registers_x86) {
  tombstone_->set_arch(Architecture::X86);

  AddRegister("eax", 0x1);
  AddRegister("ebx", 0x2);

  AddRegister("ebp", 0x10);
  AddRegister("esp", 0x11);
  AddRegister("eip", 0x12);
  AddRegister("err", 0x13);

  std::string result = tombstone_proto_to_text::get_registers(Architecture::X86, *main_thread_);

  EXPECT_MATCH(result, "    eax 00000001  ebx 00000002\\n");
  // Special registers (4 of them, 1 row)
  EXPECT_MATCH(result, "    ebp 00000010  esp 00000011  eip 00000012  err 00000013\\n");
}

TEST_F(TombstoneProtoToTextTest, get_registers_x86_64) {
  tombstone_->set_arch(Architecture::X86_64);

  AddRegister("rax", 0x1);
  AddRegister("rbx", 0x2);

  AddRegister("rbp", 0x10);
  AddRegister("rsp", 0x11);
  AddRegister("rip", 0x12);
  AddRegister("err", 0x13);

  std::string result = tombstone_proto_to_text::get_registers(Architecture::X86_64, *main_thread_);

  EXPECT_MATCH(result, "    rax 0000000000000001  rbx 0000000000000002\\n");
  // Special registers (4 of them, 1 row)
  EXPECT_MATCH(result,
               "    rbp 0000000000000010  rsp 0000000000000011  rip 0000000000000012  err "
               "0000000000000013\\n");
}

TEST_F(TombstoneProtoToTextTest, get_registers_unknown) {
  std::string result = tombstone_proto_to_text::get_registers(Architecture::NONE, *main_thread_);
  EXPECT_EQ(result, "Unknown architecture 5 printing thread registers\n");
}

TEST_F(TombstoneProtoToTextTest, get_signal_info_sender) {
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_name("SIGSEGV");
  signal.set_code(0);
  signal.set_code_name("none");
  signal.set_has_sender(true);
  signal.set_sender_pid(123);
  signal.set_sender_uid(456);
  *tombstone_->mutable_signal_info() = signal;

  std::string result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(
      result,
      "signal 11 \\(SIGSEGV\\), code 0 \\(none from pid 123, uid 456\\), fault addr --------\\n");
}

TEST_F(TombstoneProtoToTextTest, get_read_write_desc_arm32) {
  tombstone_->set_arch(Architecture::ARM32);
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_name("SIGSEGV");
  signal.set_code(0);
  signal.set_code_name("none");
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1000);
  *tombstone_->mutable_signal_info() = signal;

  // Test read (bit 11 of error_code is 0)
  AddRegister("error_code", 0x0);
  std::string result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x00001000 \\(read\\)\\n");

  // Test write (bit 11 of error_code is 1)
  main_thread_->clear_registers();
  AddRegister("error_code", 1U << 11);
  result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x00001000 \\(write\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, get_read_write_desc_arm64) {
  tombstone_->set_arch(Architecture::ARM64);
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_name("SIGSEGV");
  signal.set_code(0);
  signal.set_code_name("none");
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1000);
  *tombstone_->mutable_signal_info() = signal;

  // Test read (bit 6 of esr is 0)
  AddRegister("esr", 0x0);
  std::string result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x0000000000001000 \\(read\\)\\n");

  // Test write (bit 6 of esr is 1)
  main_thread_->clear_registers();
  AddRegister("esr", 1U << 6);
  result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x0000000000001000 \\(write\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, get_read_write_desc_x86) {
  tombstone_->set_arch(Architecture::X86);
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_name("SIGSEGV");
  signal.set_code(0);
  signal.set_code_name("none");
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1000);
  *tombstone_->mutable_signal_info() = signal;

  // Test read (bit 1 of err is 0)
  AddRegister("err", 0x0);
  std::string result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x00001000 \\(read\\)\\n");

  // Test write (bit 1 of err is 1)
  main_thread_->clear_registers();
  AddRegister("err", 1U << 1);
  result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_MATCH(result, "fault addr 0x00001000 \\(write\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, get_header_page_size_16kb) {
  tombstone_->set_page_size(16384);
  std::string result = tombstone_proto_to_text::get_header(*tombstone_);
  EXPECT_MATCH(result, "Page size: 16384 bytes\n");
  EXPECT_EQ(std::string::npos, result.find("Has been in 16 KB mode before"));
}

TEST_F(TombstoneProtoToTextTest, get_header_page_size_4kb_16kb_mode) {
  tombstone_->set_page_size(4096);
  tombstone_->set_has_been_16kb_mode(true);
  std::string result = tombstone_proto_to_text::get_header(*tombstone_);
  EXPECT_MATCH(result, "Has been in 16 KB mode before: yes\n");
  EXPECT_EQ(std::string::npos, result.find("Page size:"));
}

TEST_F(TombstoneProtoToTextTest, get_header_kernel_release) {
  tombstone_->set_kernel_release("5.10.0-custom");
  std::string result = tombstone_proto_to_text::get_header(*tombstone_);
  EXPECT_MATCH(result, "Kernel Release: '5.10.0-custom'\n");
}

TEST_F(TombstoneProtoToTextTest, get_header_guest_arch) {
  tombstone_->set_guest_arch(Architecture::ARM32);
  std::string result = tombstone_proto_to_text::get_header(*tombstone_);
  EXPECT_MATCH(result, "Guest architecture: 'arm'\n");
}

TEST_F(TombstoneProtoToTextTest, multiple_causes) {
  // Add first cause
  auto* cause1 = tombstone_->add_causes();
  cause1->set_human_readable("Cause 1 human readable");

  // Add second cause
  auto* cause2 = tombstone_->add_causes();
  cause2->set_human_readable("Cause 2 human readable");

  ProtoToString();

  EXPECT_MATCH(text_, "Note: multiple potential causes for this crash were detected");
  EXPECT_MATCH(text_, "Cause: Cause 1 human readable\\n");
  EXPECT_MATCH(text_, "Cause: Cause 2 human readable\\n");
}

TEST_F(TombstoneProtoToTextTest, heap_object_backtraces) {
  auto* cause = tombstone_->add_causes();
  cause->set_human_readable("heap use-after-free");
  auto* memory_error = cause->mutable_memory_error();
  auto* heap_object = memory_error->mutable_heap();

  heap_object->set_deallocation_tid(101);
  auto* dealloc_frame = heap_object->add_deallocation_backtrace();
  dealloc_frame->set_rel_pc(0x2000);
  dealloc_frame->set_file_name("libfoo.so");

  heap_object->set_allocation_tid(102);
  auto* alloc_frame = heap_object->add_allocation_backtrace();
  alloc_frame->set_rel_pc(0x3000);
  alloc_frame->set_file_name("libbar.so");

  ProtoToString();

  EXPECT_MATCH(text_, "deallocated by thread 101:\\n");
  EXPECT_MATCH(text_, "      #00 pc 0000000000002000  libfoo.so\\n");
  EXPECT_MATCH(text_, "allocated by thread 102:\\n");
  EXPECT_MATCH(text_, "      #00 pc 0000000000003000  libbar.so\\n");
}

TEST_F(TombstoneProtoToTextTest, memory_maps_fault_before) {
  tombstone_->set_arch(Architecture::ARM64);
  Signal signal;
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1000);
  *tombstone_->mutable_signal_info() = signal;

  auto* map = tombstone_->add_memory_mappings();
  map->set_begin_address(0x2000);
  map->set_end_address(0x3000);
  map->set_read(true);

  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_MATCH(result, "--->Fault address falls at 00000000'00001000 before any mapped regions");
}

TEST_F(TombstoneProtoToTextTest, memory_maps_fault_between) {
  tombstone_->set_arch(Architecture::ARM64);
  Signal signal;
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x2500);
  *tombstone_->mutable_signal_info() = signal;

  auto* map1 = tombstone_->add_memory_mappings();
  map1->set_begin_address(0x1000);
  map1->set_end_address(0x2000);
  map1->set_read(true);

  auto* map2 = tombstone_->add_memory_mappings();
  map2->set_begin_address(0x3000);
  map2->set_end_address(0x4000);
  map2->set_read(true);

  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_MATCH(result, "--->Fault address falls at 00000000'00002500 between mapped regions");
}

TEST_F(TombstoneProtoToTextTest, memory_maps_fault_inside) {
  tombstone_->set_arch(Architecture::ARM64);
  Signal signal;
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1500);
  *tombstone_->mutable_signal_info() = signal;

  auto* map = tombstone_->add_memory_mappings();
  map->set_begin_address(0x1000);
  map->set_end_address(0x2000);
  map->set_read(true);

  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_MATCH(result, "--->00000000'00001000-00000000'00001fff");
}

TEST_F(TombstoneProtoToTextTest, memory_maps_fault_after) {
  tombstone_->set_arch(Architecture::ARM64);
  Signal signal;
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x3000);
  *tombstone_->mutable_signal_info() = signal;

  auto* map = tombstone_->add_memory_mappings();
  map->set_begin_address(0x1000);
  map->set_end_address(0x2000);
  map->set_read(true);

  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_MATCH(result, "--->Fault address falls at 00000000'00003000 after any mapped regions");
}

TEST_F(TombstoneProtoToTextTest, memory_maps_details) {
  tombstone_->set_arch(Architecture::ARM64);
  auto* map = tombstone_->add_memory_mappings();
  map->set_begin_address(0x1000);
  map->set_end_address(0x2000);
  map->set_read(true);
  map->set_write(true);
  map->set_execute(true);
  map->set_mapping_name("/lib/foo.so");
  map->set_build_id("ABCDEF");
  map->set_load_bias(0x100);
  map->set_vmflags("shared");

  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_MATCH(result,
               "    00000000'00001000-00000000'00001fff rwx .* /lib/foo.so \\(BuildId: ABCDEF\\) "
               "\\(load bias 0x100\\)");
  EXPECT_MATCH(result, "VmFlags: shared");
}

TEST_F(TombstoneProtoToTextTest, print_open_files_unowned) {
  FD fd;
  fd.set_fd(1);
  fd.set_path("/dev/null");

  std::string result = tombstone_proto_to_text::print_open_files(fd);
  EXPECT_EQ(result, "    fd 1: /dev/null (unowned)\n");
}

TEST_F(TombstoneProtoToTextTest, print_open_files_owned) {
  FD fd;
  fd.set_fd(2);
  fd.set_path("/dev/log");
  fd.set_owner("logd");
  fd.set_tag(0x1234);

  std::string result = tombstone_proto_to_text::print_open_files(fd);
  EXPECT_EQ(result, "    fd 2: /dev/log (owned by logd 0x1234)\n");
}

TEST_F(TombstoneProtoToTextTest, print_open_files_details) {
  FD fd;
  fd.set_fd(3);
  fd.set_path("/socket");
  fd.set_details("local:127.0.0.1");

  std::string result = tombstone_proto_to_text::print_open_files(fd);
  EXPECT_EQ(result, "    fd 3: /socket (unowned) (local:127.0.0.1)\n");
}

TEST_F(TombstoneProtoToTextTest, get_logs_full) {
  auto* buffer = tombstone_->add_log_buffers();
  buffer->set_name("main");

  auto* msg1 = buffer->add_logs();
  msg1->set_timestamp("01-01 00:00:00.000");
  msg1->set_pid(100);
  msg1->set_tid(101);
  msg1->set_priority(3);  // Debug
  msg1->set_tag("TAG1");
  msg1->set_message("Message 1");

  auto* msg2 = buffer->add_logs();
  msg2->set_timestamp("01-01 00:00:01.000");
  msg2->set_pid(100);
  msg2->set_tid(102);
  msg2->set_priority(4);  // Info
  msg2->set_tag("TAG2");
  msg2->set_message("Message 2");

  std::string result = tombstone_proto_to_text::get_logs(*tombstone_, 0);

  EXPECT_MATCH(result, "--------- log main\\n");
  EXPECT_MATCH(result, "01-01 00:00:00.000   100   101 D TAG1    : Message 1\\n");
  EXPECT_MATCH(result, "01-01 00:00:01.000   100   102 I TAG2    : Message 2\\n");
}

TEST_F(TombstoneProtoToTextTest, get_logs_tail) {
  auto* buffer = tombstone_->add_log_buffers();
  buffer->set_name("system");

  auto* msg1 = buffer->add_logs();
  msg1->set_timestamp("01-01 00:00:01.000");
  msg1->set_pid(100);
  msg1->set_tid(101);
  msg1->set_priority(4);
  msg1->set_tag("TAG");
  msg1->set_message("Message 1");

  auto* msg2 = buffer->add_logs();
  msg2->set_timestamp("01-01 00:00:02.000");
  msg2->set_pid(100);
  msg2->set_tid(102);
  msg2->set_priority(4);
  msg2->set_tag("TAG");
  msg2->set_message("Message 2");

  auto* msg3 = buffer->add_logs();
  msg3->set_timestamp("01-01 00:00:03.000");
  msg3->set_pid(100);
  msg3->set_tid(103);
  msg3->set_priority(4);
  msg3->set_tag("TAG");
  msg3->set_message("Message 3");

  auto* msg4 = buffer->add_logs();
  msg4->set_timestamp("01-01 00:00:04.000");
  msg4->set_pid(100);
  msg4->set_tid(104);
  msg4->set_priority(4);
  msg4->set_tag("TAG");
  msg4->set_message("Message 4");

  auto* msg5 = buffer->add_logs();
  msg5->set_timestamp("01-01 00:00:05.000");
  msg5->set_pid(100);
  msg5->set_tid(105);
  msg5->set_priority(4);
  msg5->set_tag("TAG");
  msg5->set_message("Message 5");

  std::string result = tombstone_proto_to_text::get_logs(*tombstone_, 2);

  EXPECT_MATCH(result, "--------- tail end of log system\\n");
  EXPECT_EQ(std::string::npos, result.find("Message 1"));
  EXPECT_EQ(std::string::npos, result.find("Message 2"));
  EXPECT_EQ(std::string::npos, result.find("Message 3"));
  EXPECT_MATCH(result, "Message 4\\n");
  EXPECT_MATCH(result, "Message 5\\n");
}

TEST_F(TombstoneProtoToTextTest, mte_async_crash) {
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_code(SEGV_MTEAERR);
  signal.set_code_name("SEGV_MTEAERR");
  *tombstone_->mutable_signal_info() = signal;

  ProtoToString();

  EXPECT_MATCH(text_, "Note: This crash is a delayed async MTE crash");
  EXPECT_MATCH(text_, "Learn more about MTE reports");
}

TEST_F(TombstoneProtoToTextTest, mte_sync_crash) {
  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_code(SEGV_MTESERR);
  signal.set_code_name("SEGV_MTESERR");
  *tombstone_->mutable_signal_info() = signal;

  ProtoToString();

  EXPECT_EQ(std::string::npos, text_.find("Note: This crash is a delayed async MTE crash"));
  EXPECT_MATCH(text_, "Learn more about MTE reports");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_mte_tags) {
  tombstone_->set_arch(Architecture::ARM64);

  auto* mem = main_thread_->add_memory_dump();
  mem->set_register_name("x0");
  mem->set_begin_address(0x1000);
  mem->set_memory(std::string(16, '\0'));  // 16 bytes of memory (1 granule)

  auto* mte = mem->mutable_arm_mte_metadata();
  mte->set_memory_tags("\x0a");  // Tag for the first 16-byte granule

  ProtoToString();

  // The address should have the tag 'a' in the top byte: a000000000001000
  EXPECT_MATCH(text_, "memory near x0:\\n");
  EXPECT_MATCH(text_, "    0a00000000001000 ");
}

TEST_F(TombstoneProtoToTextTest, tag_dump) {
  tombstone_->set_arch(Architecture::ARM64);

  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_code(SEGV_MTESERR);
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1000);

  auto* metadata = signal.mutable_fault_adjacent_metadata();
  metadata->set_begin_address(0x1000);

  auto* mte = metadata->mutable_arm_mte_metadata();
  // 32 tags: 0x0 to 0xf, then 0x0 to 0xf
  std::string tags;
  for (int i = 0; i < 32; ++i) {
    tags.push_back(static_cast<char>(i % 16));
  }
  mte->set_memory_tags(tags);

  *tombstone_->mutable_signal_info() = signal;

  ProtoToString();

  EXPECT_MATCH(text_,
               "Memory tags around the fault address \\(0x1000\\), one tag per 16 bytes:\\n");
  EXPECT_MATCH(text_, "    =>0x1000:\\[0\\] 1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\\n");
  EXPECT_MATCH(text_, "      0x1100: 0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\\n");
}

TEST_F(TombstoneProtoToTextTest, guest_thread) {
  tombstone_->set_guest_arch(Architecture::ARM32);

  Thread guest_thread;
  guest_thread.set_id(200);
  guest_thread.set_name("guest_thread");

  // Add a register to guest thread
  auto* reg = guest_thread.add_registers();
  reg->set_name("r0");
  reg->set_u64(0x9999);

  // Add a frame
  auto* frame = guest_thread.add_current_backtrace();
  frame->set_rel_pc(0x5000);
  frame->set_file_name("libguest.so");

  auto symbolize = [](const BacktraceFrame& frame) {
    return "SYMBOLIZE " + frame.build_id() + " " + std::to_string(frame.pc()) + "\n";
  };

  std::string result =
      tombstone_proto_to_text::print_guest_thread(symbolize, *tombstone_, guest_thread, 200, false);

  EXPECT_MATCH(result, "Guest thread information for tid: 200");
  EXPECT_MATCH(result, "  r0  00009999");  // ARM32 register format (8 hex chars)
  EXPECT_MATCH(result, "1 total frames");
  EXPECT_MATCH(result,
               "      #00 pc 0000000000005000  libguest.so");  // Host ARM64 width (16 hex chars)
}

TEST_F(TombstoneProtoToTextTest, get_header_ppid_zero) {
  tombstone_->set_ppid(0);
  ProtoToString();
  EXPECT_MATCH(text_, "pid: 100, tid: 100, name: main");
  EXPECT_EQ(std::string::npos, text_.find("ppid:"));
}

TEST_F(TombstoneProtoToTextTest, backtrace_file_map_offset) {
  BacktraceFrame* frame = main_thread_->add_current_backtrace();
  frame->set_rel_pc(0x1000);
  frame->set_file_name("test.so");
  frame->set_file_map_offset(0x2000);
  ProtoToString();
  EXPECT_MATCH(text_, "test\\.so \\(offset 0x2000\\)");
}

TEST_F(TombstoneProtoToTextTest, get_memory_maps_empty) {
  std::string result = tombstone_proto_to_text::get_memory_maps(*tombstone_);
  EXPECT_EQ(result, "No memory maps found\n");
}

TEST_F(TombstoneProtoToTextTest, get_signal_info_missing) {
  tombstone_->clear_signal_info();
  std::string result = tombstone_proto_to_text::get_signal_info(*tombstone_);
  EXPECT_EQ(result, "signal information missing\n");
}

TEST_F(TombstoneProtoToTextTest, get_text_missing_main_thread) {
  tombstone_->mutable_threads()->clear();
  ProtoToString();
  EXPECT_MATCH(text_, "failed to find entry for main thread in tombstone\n");
}

TEST_F(TombstoneProtoToTextTest, tag_dump_partial) {
  tombstone_->set_arch(Architecture::ARM64);

  Signal signal;
  signal.set_number(SIGSEGV);
  signal.set_code(SEGV_MTESERR);
  signal.set_has_fault_address(true);
  signal.set_fault_address(0x1010);

  auto* metadata = signal.mutable_fault_adjacent_metadata();
  metadata->set_begin_address(0x1010);

  auto* mte = metadata->mutable_arm_mte_metadata();
  std::string tags = "\x1\x2\x3\x4\x5";
  mte->set_memory_tags(tags);

  *tombstone_->mutable_signal_info() = signal;

  ProtoToString();

  EXPECT_MATCH(
      text_,
      "    =>0x1000: \\. \\[1\\] 2  3  4  5  \\.  \\.  \\.  \\.  \\.  \\.  \\.  \\.  \\.  \\.");
}

TEST_F(TombstoneProtoToTextTest, memory_dump_printable_ascii) {
  tombstone_->set_arch(Architecture::ARM64);
  AddMemoryDump("/lib/fake.so", 0x1000, 0x2000, {0x0000000044434241, 0x0});
  ProtoToString();
  EXPECT_MATCH(text_, "memory near r0 \\(/lib/fake\\.so\\):");
  EXPECT_MATCH(text_,
               "    0000000000001000 0000000044434241 0000000000000000  "
               "ABCD\\.\\.\\.\\.\\.\\.\\.\\.\\.\\.\\.\\.  \\[ XXX, XXX \\]");
}

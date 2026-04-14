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

#include <android-base/test_utils.h>

#include "libdebuggerd/tombstone.h"
#include "libdebuggerd/tombstone_proto_to_text.h"
#include "tombstone.pb.h"

using CallbackType = std::function<void(const std::string& line, bool should_log)>;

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
    EXPECT_TRUE(tombstone_proto_to_text(
        *tombstone_,
        [this](const std::string& line, bool should_log) {
          if (should_log) {
            text_ += "LOG ";
          }
          text_ += line + '\n';
        },
        [&](const BacktraceFrame& frame) {
          text_ += "SYMBOLIZE " + frame.build_id() + " " + std::to_string(frame.pc()) + "\n";
        },
        display_sp));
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

  Thread* main_thread_;
  std::string text_;
  std::unique_ptr<Tombstone> tombstone_;
};

TEST_F(TombstoneProtoToTextTest, tagged_addr_ctrl) {
  main_thread_->set_tagged_addr_ctrl(0);
  ProtoToString();
  EXPECT_MATCH(text_, "LOG tagged_addr_ctrl: 0000000000000000\\n");

  main_thread_->set_tagged_addr_ctrl(PR_TAGGED_ADDR_ENABLE);
  ProtoToString();
  EXPECT_MATCH(text_, "LOG tagged_addr_ctrl: 0000000000000001 \\(PR_TAGGED_ADDR_ENABLE\\)\\n");

  main_thread_->set_tagged_addr_ctrl(PR_TAGGED_ADDR_ENABLE | PR_MTE_TCF_SYNC |
                                     (0xfffe << PR_MTE_TAG_SHIFT));
  ProtoToString();
  EXPECT_MATCH(text_,
               "LOG tagged_addr_ctrl: 000000000007fff3 \\(PR_TAGGED_ADDR_ENABLE, PR_MTE_TCF_SYNC, "
               "mask 0xfffe\\)\\n");

  main_thread_->set_tagged_addr_ctrl(0xf0000000 | PR_TAGGED_ADDR_ENABLE | PR_MTE_TCF_SYNC |
                                     PR_MTE_TCF_ASYNC | (0xfffe << PR_MTE_TAG_SHIFT));
  ProtoToString();
  EXPECT_MATCH(text_,
               "LOG tagged_addr_ctrl: 00000000f007fff7 \\(PR_TAGGED_ADDR_ENABLE, PR_MTE_TCF_SYNC, "
               "PR_MTE_TCF_ASYNC, mask 0xfffe, unknown 0xf0000000\\)\\n");
}

TEST_F(TombstoneProtoToTextTest, pac_enabled_keys) {
  main_thread_->set_pac_enabled_keys(0);
  ProtoToString();
  EXPECT_MATCH(text_, "LOG pac_enabled_keys: 0000000000000000\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY);
  ProtoToString();
  EXPECT_MATCH(text_, "LOG pac_enabled_keys: 0000000000000001 \\(PR_PAC_APIAKEY\\)\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY | PR_PAC_APDBKEY);
  ProtoToString();
  EXPECT_MATCH(text_,
               "LOG pac_enabled_keys: 0000000000000009 \\(PR_PAC_APIAKEY, PR_PAC_APDBKEY\\)\\n");

  main_thread_->set_pac_enabled_keys(PR_PAC_APIAKEY | PR_PAC_APDBKEY | 0x1000);
  ProtoToString();
  EXPECT_MATCH(text_,
               "LOG pac_enabled_keys: 0000000000001009 \\(PR_PAC_APIAKEY, PR_PAC_APDBKEY, unknown "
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
  EXPECT_MATCH(text_, "\\nLOG uid: 0\\n");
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

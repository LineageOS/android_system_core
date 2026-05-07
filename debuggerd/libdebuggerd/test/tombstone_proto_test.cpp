/*
 * Copyright (C) 2026 The Android Open Source Project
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
#include <libdebuggerd/tombstone.h>
#include <unwindstack/AndroidUnwinder.h>
#include <unwindstack/Demangle.h>
#include "tombstone.pb.h"

TEST(tombstone_proto, fill_in_backtrace_frame_demangle) {
  BacktraceFrame frame;
  unwindstack::FrameData frame_data;
  frame_data.function_name = "_Z3foov";

  fill_in_backtrace_frame(&frame, frame_data);

  EXPECT_EQ(frame.function_name(), "foo()");
}

TEST(tombstone_proto, fill_in_backtrace_frame_no_demangle) {
  BacktraceFrame frame;
  unwindstack::FrameData frame_data;
  frame_data.function_name = "foo";

  fill_in_backtrace_frame(&frame, frame_data);

  EXPECT_EQ(frame.function_name(), "foo");
}

TEST(tombstone_proto, fill_in_backtrace_frame_empty) {
  BacktraceFrame frame;
  unwindstack::FrameData frame_data;
  frame_data.function_name = "";

  fill_in_backtrace_frame(&frame, frame_data);

  EXPECT_TRUE(frame.function_name().empty());
}

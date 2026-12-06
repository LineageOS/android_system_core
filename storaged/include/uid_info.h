/*
 * Copyright (C) 2017 The Android Open Source Project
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
#ifndef _UID_INFO_H_
#define _UID_INFO_H_

#include <string>
#include <unordered_map>
#include <vector>

#include <android/os/storaged/IoStats.h>
#include <android/os/storaged/TaskInfo.h>
#include <android/os/storaged/UidInfo.h>

namespace android {
namespace os {
namespace storaged {

enum uid_stat_t { FOREGROUND = 0, BACKGROUND = 1, UID_STATS = 2 };

enum charger_stat_t { CHARGER_OFF = 0, CHARGER_ON = 1, CHARGER_STATS = 2 };

enum io_type_t { READ = 0, WRITE = 1, IO_TYPES = 2 };

}  // namespace storaged
}  // namespace os
}  // namespace android

#endif /*  _UID_INFO_H_ */
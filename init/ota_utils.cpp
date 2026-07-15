/*
 * Copyright (C) 2025 The Android Open Source Project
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

#include "ota_utils.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <fs_mgr.h>

namespace android {
namespace init {

bool IsUnverifiedOtaInProgress() {
    std::string content;
    if (!android::base::ReadFileToString("/metadata/ota/state", &content)) {
        return false;
    }
    return content == "Unverified";
}

bool AttemptingToBootNewSlot() {
    std::string source_slot;
    if (!android::base::ReadFileToString("/metadata/ota/snapshot-boot", &source_slot)) {
        return false;
    }
    std::string current_slot = fs_mgr_get_slot_suffix();
    if (current_slot.empty() || source_slot == current_slot) {
        return false;
    }
    return true;
}

}  // namespace init
}  // namespace android

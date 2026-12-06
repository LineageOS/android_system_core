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

#pragma once

namespace android {
namespace init {

// This does not check the slot; it simply checks the install state, so it may
// have false positives if used to determine whether we are actually booting
// an unverified OTA. It is primarily used to decide whether instrumentation
// is needed for rollback diagnostics.
bool IsUnverifiedOtaInProgress();

// Returns whether we are currently booting into an OTA and sys.boot_complete
// has not yet triggered or marked the new slot as successful.
bool AttemptingToBootNewSlot();

}  // namespace init
}  // namespace android

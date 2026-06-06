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

#pragma once

#include <android-base/result.h>

#ifdef _WIN32
#include <android-base/errors.h>
#include <windows.h>
#include <winsock2.h>

namespace fastboot {

struct WindowsError : public android::base::Errno {
    explicit WindowsError(DWORD err) : android::base::Errno(static_cast<int>(err)) {}
    std::string print() const {
        return android::base::SystemErrorCodeToString(static_cast<unsigned int>(val_));
    }
};

inline android::base::Error<WindowsError> WinError(DWORD code) {
    return android::base::Error<WindowsError>(WindowsError(code));
}

inline android::base::Error<WindowsError> WinError() {
    return WinError(GetLastError());
}

inline android::base::Error<WindowsError> WinsockError() {
    return WinError(WSAGetLastError());
}

inline auto SocketError() {
    return WinsockError();
}

}  // namespace fastboot

#else

namespace fastboot {

inline auto SocketError() {
    return android::base::ErrnoError();
}

}  // namespace fastboot

#endif

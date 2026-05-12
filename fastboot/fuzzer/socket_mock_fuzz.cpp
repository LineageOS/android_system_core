/*
 * Copyright (C) 2021 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at:
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

#include "socket_mock_fuzz.h"

using android::base::Error;

SocketMockFuzz::SocketMockFuzz() : Socket(INVALID_SOCKET) {}

SocketMockFuzz::~SocketMockFuzz() {}

Result<void> SocketMockFuzz::Send(const void* data, size_t length) {
    if (events_.empty()) {
        return Error() << "Send() was called when no events were ready";
    }

    if (events_.front().type != EventType::kSend) {
        return Error() << "Send() was called out-of-order";
    }

    std::string message(reinterpret_cast<const char*>(data), length);
    if (events_.front().message != message) {
        return Error() << "Send() message mismatch";
    }

    bool return_value = events_.front().status;
    events_.pop();
    if (!return_value) {
        return Error() << "mocked send failure";
    }
    return {};
}

// Mock out multi-buffer send to be one large send, since that's what it should looks like from
// the user's perspective.
Result<void> SocketMockFuzz::Send(std::vector<cutils_socket_buffer_t> buffers) {
    std::string data;
    for (const auto& buffer : buffers) {
        data.append(reinterpret_cast<const char*>(buffer.data), buffer.length);
    }
    return Send(data.data(), data.size());
}

Result<size_t> SocketMockFuzz::Receive(void* data, size_t length, int /*timeout_ms*/) {
    if (events_.empty()) {
        return Error() << "Receive() was called when no message was ready";
    }

    const Event& event = events_.front();
    if (event.type != EventType::kReceive) {
        return Error() << "Receive() was called out-of-order";
    }

    const std::string& message = event.message;
    if (message.length() > length) {
        return Error() << "Receive(): not enough bytes (" << length << ") for " << message;
    }

    receive_timed_out_ = event.status;
    Result<size_t> result = message.length();

    // Empty message indicates failure.
    if (message.empty()) {
        result = Error() << (receive_timed_out_ ? "timeout" : "receive failure");
    } else {
        memcpy(data, message.data(), message.length());
    }

    events_.pop();
    return result;
}

void SocketMockFuzz::Close() {}

Result<std::unique_ptr<Socket>> SocketMockFuzz::Accept() {
    if (events_.empty()) {
        return Error() << "Accept() was called when no events were ready";
    }

    if (events_.front().type != EventType::kAccept) {
        return Error() << "Accept() was called out-of-order";
    }

    std::unique_ptr<Socket> sock = std::move(events_.front().sock);
    events_.pop();
    if (!sock) {
        return Error() << "mocked accept failure";
    }
    return std::move(sock);
}

void SocketMockFuzz::ExpectSend(std::string message) {
    events_.push(Event(EventType::kSend, std::move(message), true, nullptr));
}

void SocketMockFuzz::ExpectSendFailure(std::string message) {
    events_.push(Event(EventType::kSend, std::move(message), false, nullptr));
}

void SocketMockFuzz::AddReceive(std::string message) {
    events_.push(Event(EventType::kReceive, std::move(message), false, nullptr));
}

void SocketMockFuzz::AddReceiveTimeout() {
    events_.push(Event(EventType::kReceive, "", true, nullptr));
}

void SocketMockFuzz::AddReceiveFailure() {
    events_.push(Event(EventType::kReceive, "", false, nullptr));
}

void SocketMockFuzz::AddAccept(std::unique_ptr<Socket> sock) {
    events_.push(Event(EventType::kAccept, "", false, std::move(sock)));
}

SocketMockFuzz::Event::Event(EventType _type, std::string _message, ssize_t _status,
                             std::unique_ptr<Socket> _sock)
    : type(_type), message(_message), status(_status), sock(std::move(_sock)) {}

/*
 * Copyright (C) 2016 The Android Open Source Project
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 * OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
 * OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include "tcp.h"

#include <android-base/parseint.h>
#include <android-base/stringprintf.h>

using android::base::Error;

namespace tcp {

static constexpr int kProtocolVersion = 1;
static constexpr size_t kHandshakeLength = 4;
static constexpr int kHandshakeTimeoutMs = 2000;

// Extract the big-endian 8-byte message length into a 64-bit number.
static uint64_t ExtractMessageLength(const void* buffer) {
    uint64_t ret = 0;
    for (int i = 0; i < 8; ++i) {
        ret |= uint64_t{reinterpret_cast<const uint8_t*>(buffer)[i]} << (56 - i * 8);
    }
    return ret;
}

// Encode the 64-bit number into a big-endian 8-byte message length.
static void EncodeMessageLength(uint64_t length, void* buffer) {
    for (int i = 0; i < 8; ++i) {
        reinterpret_cast<uint8_t*>(buffer)[i] = length >> (56 - i * 8);
    }
}

class TcpTransport : public Transport {
  public:
    // Factory function so we can return nullptr if initialization fails.
    static std::unique_ptr<TcpTransport> NewTransport(std::unique_ptr<Socket> socket,
                                                      std::string* error);

    ~TcpTransport() override = default;

    Result<size_t> Read(void* data, size_t length) override;
    Result<size_t> Write(const void* data, size_t length) override;
    void Close() override;
    void Reset() override;

  private:
    explicit TcpTransport(std::unique_ptr<Socket> sock) : socket_(std::move(sock)) {}

    // Connects to the device and performs the initial handshake.
    Result<void> InitializeProtocol();

    std::unique_ptr<Socket> socket_;
    uint64_t message_bytes_left_ = 0;

    DISALLOW_COPY_AND_ASSIGN(TcpTransport);
};

std::unique_ptr<TcpTransport> TcpTransport::NewTransport(std::unique_ptr<Socket> socket,
                                                         std::string* error) {
    std::unique_ptr<TcpTransport> transport(new TcpTransport(std::move(socket)));

    if (auto result = transport->InitializeProtocol(); !result.ok()) {
        if (error) *error = result.error().message();
        return nullptr;
    }

    return transport;
}

// These error strings are checked in tcp_test.cpp and should be kept in sync.
Result<void> TcpTransport::InitializeProtocol() {
    std::string handshake_message(android::base::StringPrintf("FB%02d", kProtocolVersion));

    if (auto result = socket_->Send(handshake_message.c_str(), kHandshakeLength); !result.ok()) {
        return Error() << "Failed to send initialization message (" << result.error().message()
                       << ")";
    }

    char buffer[kHandshakeLength + 1];
    buffer[kHandshakeLength] = '\0';
    auto result = socket_->ReceiveAll(buffer, kHandshakeLength, kHandshakeTimeoutMs);
    if (!result.ok() || *result != kHandshakeLength) {
        return Error() << "No initialization message received ("
                       << (result.ok() ? "incomplete read" : result.error().message())
                       << "). Target may not support TCP fastboot";
    }

    if (memcmp(buffer, "FB", 2) != 0) {
        return Error()
               << "Unrecognized initialization message. Target may not support TCP fastboot";
    }

    int version = 0;
    if (!android::base::ParseInt(buffer + 2, &version) || version < kProtocolVersion) {
        return Error() << "Unknown TCP protocol version " << (buffer + 2) << " (host version "
                       << android::base::StringPrintf("%02d", kProtocolVersion) << ")";
    }

    return {};
}

Result<size_t> TcpTransport::Read(void* data, size_t length) {
    if (socket_ == nullptr) {
        return Error() << "socket is closed";
    }

    // Unless we're mid-message, read the next 8-byte message length.
    if (message_bytes_left_ == 0) {
        char buffer[8];
        auto result = socket_->ReceiveAll(buffer, 8, 0);
        if (!result.ok() || *result != 8) {
            Close();
            return Error() << "failed to read message length: "
                           << (result.ok() ? "incomplete read" : result.error().message());
        }
        message_bytes_left_ = ExtractMessageLength(buffer);
    }

    // Now read the message (up to |length| bytes).
    if (length > message_bytes_left_) {
        length = message_bytes_left_;
    }
    auto result = socket_->ReceiveAll(data, length, 0);
    if (!result.ok()) {
        Close();
        return result.error();
    } else {
        size_t bytes_read = *result;
        message_bytes_left_ -= bytes_read;
        return bytes_read;
    }
}

Result<size_t> TcpTransport::Write(const void* data, size_t length) {
    if (socket_ == nullptr) {
        return Error() << "socket is closed";
    }

    // Use multi-buffer writes for better performance.
    char header[8];
    EncodeMessageLength(length, header);
    if (auto result =
                socket_->Send(std::vector<cutils_socket_buffer_t>{{header, 8}, {data, length}});
        !result.ok()) {
        Close();
        return Error() << "failed to write message: " << result.error().message();
    }

    return length;
}

void TcpTransport::Close() {
    if (socket_ == nullptr) {
        return;
    }

    socket_->Close();
    socket_.reset();
}

void TcpTransport::Reset() {}

std::unique_ptr<Transport> Connect(const std::string& hostname, int port, std::string* error) {
    auto result = Socket::NewClient(Socket::Protocol::kTcp, hostname, port);
    if (!result.ok()) {
        if (error) *error = result.error().message();
        return nullptr;
    }
    return internal::Connect(std::move(*result), error);
}

namespace internal {

std::unique_ptr<Transport> Connect(std::unique_ptr<Socket> sock, std::string* error) {
    if (sock == nullptr) {
        // If Socket creation failed |error| is already set.
        return nullptr;
    }

    return TcpTransport::NewTransport(std::move(sock), error);
}

}  // namespace internal

}  // namespace tcp

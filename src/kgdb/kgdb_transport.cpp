#include "kgdb_transport.hpp"

#include <ws2tcpip.h>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <iterator>
#include <limits>
#include <sstream>
#include <utility>

namespace {
bool validHex(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(),
        [](unsigned char ch) { return std::isxdigit(ch) != 0; });
}

bool parseLittleEndian64(const std::string& text, uint64_t& value) {
    if (text.size() != 16 || !validHex(text)) return false;
    uint64_t parsed = 0;
    for (int i = 7; i >= 0; --i) {
        const unsigned int byte = std::stoul(text.substr(static_cast<size_t>(i) * 2, 2), nullptr, 16);
        parsed = (parsed << 8) | byte;
    }
    value = parsed;
    return true;
}

constexpr size_t kMaximumRspPacketSize = 1024 * 1024;
constexpr size_t kQxferChunkSize = 1024;
}

void RspTransport::ResetProtocolState() {
    ackMode_ = true;
    noAckAttempted_ = false;
    buffered_.clear();
}

bool RspTransport::ReadByte(char& byte) {
    if (!buffered_.empty()) {
        byte = buffered_.front();
        buffered_.erase(buffered_.begin());
        return true;
    }
    size_t count = 0;
    return ReadRaw(&byte, 1, count) && count == 1;
}

bool RspTransport::Send(const std::string& packet) {
    if (!IsConnected() || packet.empty()) return false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!WriteRaw(packet.data(), packet.size())) {
            Close();
            return false;
        }
        if (!ackMode_) return true;

        for (;;) {
            char response = '\0';
            if (!ReadByte(response)) {
                Close();
                return false;
            }
            if (response == '+') return true;
            if (response == '-') break;
            if (response == '$') {
                buffered_.insert(buffered_.begin(), response);
                ackMode_ = false;
                noAckAttempted_ = true;
                return true;
            }
        }
    }
    return false;
}

bool RspTransport::Receive(std::string& packet) {
    if (!IsConnected()) return false;
    packet.clear();
    for (;;) {
        char ch = '\0';
        if (!ReadByte(ch)) {
            Close();
            return false;
        }
        if (ch != '$') continue;

        std::string candidate(1, '$');
        bool checksumStarted = false;
        size_t checksumBytes = 0;
        while (candidate.size() <= kMaximumRspPacketSize) {
            if (!ReadByte(ch)) {
                Close();
                return false;
            }
            candidate += ch;
            if (checksumStarted) {
                if (++checksumBytes == 2) break;
            } else if (ch == '#') {
                checksumStarted = true;
            }
        }
        if (candidate.size() > kMaximumRspPacketSize) {
            Close();
            return false;
        }

        std::string payload;
        const bool valid = GdbRspProtocol::ExtractPayload(candidate, payload);
        if (ackMode_) {
            const char ack = valid ? '+' : '-';
            if (!WriteRaw(&ack, 1)) {
                Close();
                return false;
            }
        }
        if (!valid) {
            if (!ackMode_) return false;
            continue;
        }
        packet = std::move(candidate);
        return true;
    }
}

bool RspTransport::NegotiateNoAckMode() {
    if (noAckAttempted_) return !ackMode_;
    noAckAttempted_ = true;
    if (!Send(GdbRspProtocol::FormatPacket("QStartNoAckMode"))) return false;
    std::string response;
    std::string payload;
    if (!Receive(response) || !GdbRspProtocol::ExtractPayload(response, payload) || payload != "OK")
        return false;
    ackMode_ = false;
    return true;
}

TcpTransport::TcpTransport(std::string host, int port) : host_(std::move(host)), port_(port) {}
TcpTransport::~TcpTransport() { Close(); }

bool TcpTransport::Open() {
    Close();
    ResetProtocolState();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* addresses = nullptr;
    const std::string portText = std::to_string(port_);
    if (getaddrinfo(host_.c_str(), portText.c_str(), &hints, &addresses) != 0) return false;

    for (addrinfo* address = addresses; address; address = address->ai_next) {
        SOCKET candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate == INVALID_SOCKET) continue;

        u_long nonBlocking = 1;
        if (ioctlsocket(candidate, FIONBIO, &nonBlocking) == SOCKET_ERROR) {
            closesocket(candidate);
            continue;
        }
        int connectResult = connect(candidate, address->ai_addr, static_cast<int>(address->ai_addrlen));
        if (connectResult == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set writable;
            fd_set exceptional;
            FD_ZERO(&writable);
            FD_ZERO(&exceptional);
            FD_SET(candidate, &writable);
            FD_SET(candidate, &exceptional);
            timeval timeout{3, 0};
            connectResult = select(0, nullptr, &writable, &exceptional, &timeout);
            if (connectResult > 0) {
                int socketError = 0;
                int errorSize = sizeof(socketError);
                if (!FD_ISSET(candidate, &writable) ||
                    getsockopt(candidate, SOL_SOCKET, SO_ERROR,
                        reinterpret_cast<char*>(&socketError), &errorSize) == SOCKET_ERROR ||
                    socketError != 0) {
                    connectResult = SOCKET_ERROR;
                } else {
                    connectResult = 0;
                }
            } else {
                connectResult = SOCKET_ERROR;
            }
        }

        nonBlocking = 0;
        const bool restored = ioctlsocket(candidate, FIONBIO, &nonBlocking) != SOCKET_ERROR;
        if (connectResult == 0 && restored) {
            const DWORD timeoutMs = 3000;
            setsockopt(candidate, SOL_SOCKET, SO_RCVTIMEO,
                reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
            setsockopt(candidate, SOL_SOCKET, SO_SNDTIMEO,
                reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
            socket_ = candidate;
            connected_ = true;
            break;
        }
        closesocket(candidate);
    }
    freeaddrinfo(addresses);
    return connected_;
}

void TcpTransport::Close() {
    if (socket_ != INVALID_SOCKET) closesocket(socket_);
    socket_ = INVALID_SOCKET;
    connected_ = false;
}

bool TcpTransport::ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) {
    bytesRead = 0;
    if (!connected_ || capacity == 0) return false;
    const int count = recv(socket_, buffer,
        static_cast<int>((std::min)(capacity, static_cast<size_t>((std::numeric_limits<int>::max)()))), 0);
    if (count <= 0) return false;
    bytesRead = static_cast<size_t>(count);
    return true;
}

bool TcpTransport::WriteRaw(const char* buffer, size_t size) {
    if (!connected_) return false;
    size_t sentTotal = 0;
    while (sentTotal < size) {
        const int request = static_cast<int>((std::min)(size - sentTotal,
            static_cast<size_t>((std::numeric_limits<int>::max)())));
        const int sent = send(socket_, buffer + sentTotal, request, 0);
        if (sent <= 0) return false;
        sentTotal += static_cast<size_t>(sent);
    }
    return true;
}

bool TcpTransport::IsConnected() const { return connected_; }

HyperVPipeTransport::HyperVPipeTransport(std::string pipeName) : pipeName_(std::move(pipeName)) {}
HyperVPipeTransport::~HyperVPipeTransport() { Close(); }

bool HyperVPipeTransport::Open() {
    Close();
    ResetProtocolState();
    const std::string path = "\\\\.\\pipe\\" + pipeName_;
    pipe_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    connected_ = pipe_ != INVALID_HANDLE_VALUE;
    return connected_;
}

void HyperVPipeTransport::Close() {
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
    pipe_ = INVALID_HANDLE_VALUE;
    connected_ = false;
}

bool HyperVPipeTransport::ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) {
    bytesRead = 0;
    if (!connected_ || capacity == 0) return false;
    DWORD count = 0;
    const DWORD request = static_cast<DWORD>((std::min)(capacity,
        static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
    if (!ReadFile(pipe_, buffer, request, &count, nullptr) || count == 0) return false;
    bytesRead = count;
    return true;
}

bool HyperVPipeTransport::WriteRaw(const char* buffer, size_t size) {
    if (!connected_) return false;
    size_t writtenTotal = 0;
    while (writtenTotal < size) {
        const DWORD request = static_cast<DWORD>((std::min)(size - writtenTotal,
            static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
        DWORD written = 0;
        if (!WriteFile(pipe_, buffer + writtenTotal, request, &written, nullptr) || written == 0) return false;
        writtenTotal += written;
    }
    return true;
}

bool HyperVPipeTransport::IsConnected() const { return connected_; }

std::string GdbRspProtocol::ComputeChecksum(const std::string& data) {
    unsigned char checksum = 0;
    for (unsigned char ch : data) checksum = static_cast<unsigned char>(checksum + ch);
    std::ostringstream output;
    output << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned int>(checksum);
    return output.str();
}

std::string GdbRspProtocol::FormatPacket(const std::string& payload) {
    return "$" + payload + "#" + ComputeChecksum(payload);
}

bool GdbRspProtocol::ExtractPayload(const std::string& packet, std::string& payload) {
    const size_t start = packet.find('$');
    if (start == std::string::npos) return false;
    const size_t checksumStart = packet.find('#', start + 1);
    if (checksumStart == std::string::npos || packet.size() != checksumStart + 3) return false;
    payload = packet.substr(start + 1, checksumStart - start - 1);
    const std::string checksum = packet.substr(checksumStart + 1, 2);
    if (!validHex(checksum)) return false;
    std::string expected = ComputeChecksum(payload);
    std::transform(expected.begin(), expected.end(), expected.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    std::string actual = checksum;
    std::transform(actual.begin(), actual.end(), actual.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return expected == actual;
}

bool GdbRspProtocol::ParseGRegisters(const std::string& reply, CpuContext64& context) {
    std::string payload;
    if (!ExtractPayload(reply, payload) || payload.size() < 17 * 16 || payload[0] == 'E') return false;
    CpuContext64 parsed{};
    uint64_t* registers[] = {
        &parsed.rax, &parsed.rbx, &parsed.rcx, &parsed.rdx, &parsed.rsi, &parsed.rdi,
        &parsed.rbp, &parsed.rsp, &parsed.r8, &parsed.r9, &parsed.r10, &parsed.r11,
        &parsed.r12, &parsed.r13, &parsed.r14, &parsed.r15, &parsed.rip
    };
    for (size_t i = 0; i < std::size(registers); ++i) {
        if (!parseLittleEndian64(payload.substr(i * 16, 16), *registers[i])) return false;
    }
    if (payload.size() >= 18 * 16 && !parseLittleEndian64(payload.substr(17 * 16, 16), parsed.rflags))
        return false;
    parsed.valid = true;
    context = parsed;
    return true;
}

bool ReadQXferObject(IKgdbTransport& transport, const std::string& object,
    const std::string& annex, std::string& contents, size_t maximumSize) {
    contents.clear();
    size_t offset = 0;
    while (contents.size() < maximumSize) {
        std::ostringstream command;
        command << "qXfer:" << object << ":read:" << annex << ":"
                << std::hex << offset << "," << kQxferChunkSize;
        if (!transport.Send(GdbRspProtocol::FormatPacket(command.str()))) return false;
        std::string packet;
        std::string payload;
        if (!transport.Receive(packet) || !GdbRspProtocol::ExtractPayload(packet, payload) ||
            payload.empty() || (payload[0] != 'm' && payload[0] != 'l')) return false;

        const std::string chunk = payload.substr(1);
        if (chunk.size() > maximumSize - contents.size()) return false;
        contents += chunk;
        if (payload[0] == 'l') return true;
        if (chunk.empty()) return false;
        offset += chunk.size();
    }
    return false;
}

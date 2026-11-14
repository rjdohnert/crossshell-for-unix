#include "kgdb_transport.hpp"
#include "kgdb_dump.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

class MockRspTransport final : public RspTransport {
public:
    explicit MockRspTransport(std::string qxferContents = {}, bool rejectFirstPacket = false) :
        qxferContents_(std::move(qxferContents)), rejectFirstPacket_(rejectFirstPacket) {}

    bool Open() override { connected_ = true; ResetProtocolState(); return true; }
    void Close() override { connected_ = false; }
    bool IsConnected() const override { return connected_; }
    size_t PacketCount() const { return packetCount_; }

protected:
    bool ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) override {
        bytesRead = 0;
        if (!connected_ || incoming_.empty() || capacity == 0) return false;
        *buffer = incoming_.front();
        incoming_.pop_front();
        bytesRead = 1;
        return true;
    }

    bool WriteRaw(const char* buffer, size_t size) override {
        if (!connected_) return false;
        if (size == 1 && buffer[0] != '$') return true;

        const std::string packet(buffer, size);
        std::string payload;
        if (!GdbRspProtocol::ExtractPayload(packet, payload)) return false;
        ++packetCount_;
        if (rejectFirstPacket_) {
            rejectFirstPacket_ = false;
            Queue("-");
            return true;
        }

        if (payload == "QStartNoAckMode") {
            Queue("+");
            Queue(GdbRspProtocol::FormatPacket("OK"));
            return true;
        }

        if (payload.rfind("qXfer:", 0) == 0) {
            const size_t colon = payload.rfind(':');
            const size_t comma = payload.find(',', colon + 1);
            if (colon == std::string::npos || comma == std::string::npos) return false;
            const size_t offset = std::stoull(payload.substr(colon + 1, comma - colon - 1), nullptr, 16);
            const size_t count = (std::min)(static_cast<size_t>(1024),
                qxferContents_.size() - (std::min)(offset, qxferContents_.size()));
            const bool more = offset + count < qxferContents_.size();
            Queue(GdbRspProtocol::FormatPacket(std::string(1, more ? 'm' : 'l') +
                qxferContents_.substr(offset, count)));
            return true;
        }

        Queue("+");
        Queue(GdbRspProtocol::FormatPacket("S05"));
        return true;
    }

private:
    void Queue(const std::string& data) {
        incoming_.insert(incoming_.end(), data.begin(), data.end());
    }

    std::string qxferContents_;
    std::deque<char> incoming_;
    bool connected_{false};
    bool rejectFirstPacket_{false};
    size_t packetCount_{0};
};

namespace {
void put16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
}

void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

void put64(std::vector<uint8_t>& bytes, size_t offset, uint64_t value) {
    for (size_t i = 0; i < 8; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

std::vector<uint8_t> makeElfCore() {
    std::vector<uint8_t> bytes(189, 0);
    bytes[0] = 0x7f; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
    bytes[4] = 2; bytes[5] = 1; bytes[6] = 1;
    put16(bytes, 16, 4);
    put16(bytes, 18, 62);
    put32(bytes, 20, 1);
    put64(bytes, 32, 64);
    put16(bytes, 52, 64);
    put16(bytes, 54, 56);
    put16(bytes, 56, 2);

    put32(bytes, 64, 4);
    put64(bytes, 72, 176);
    put64(bytes, 96, 12);
    put64(bytes, 104, 12);

    put32(bytes, 120, 1);
    put64(bytes, 128, 188);
    put64(bytes, 152, 1);
    put64(bytes, 160, 1);
    bytes[188] = 0xaa;
    return bytes;
}
}

int main() {
    std::string registers;
    for (int i = 0; i < 18; ++i) registers += "0100000000000000";

    CpuContext64 context{};
    if (!GdbRspProtocol::ParseGRegisters(GdbRspProtocol::FormatPacket(registers), context) ||
        !context.valid || context.rax != 1 || context.rip != 1 || context.rflags != 1) {
        std::cerr << "valid little-endian register packet was rejected\n";
        return 1;
    }

    std::string badChecksum = GdbRspProtocol::FormatPacket(registers);
    badChecksum.back() = badChecksum.back() == '0' ? '1' : '0';
    CpuContext64 rejected{};
    if (GdbRspProtocol::ParseGRegisters(badChecksum, rejected) || rejected.valid) {
        std::cerr << "bad checksum was accepted\n";
        return 1;
    }

    registers[0] = 'g';
    if (GdbRspProtocol::ParseGRegisters(GdbRspProtocol::FormatPacket(registers), rejected)) {
        std::cerr << "non-hex register data was accepted\n";
        return 1;
    }

    std::string host;
    int port = 0;
    if (!ParseHostPort("[::1]:1234", host, port, 0) || host != "::1" || port != 1234 ||
        ParseHostPort("host:not-a-port", host, port, 0)) {
        std::cerr << "host/port validation failed\n";
        return 1;
    }

    MockRspTransport ackTransport({}, true);
    if (!ackTransport.Open() || !ackTransport.Send(GdbRspProtocol::FormatPacket("?"))) {
        std::cerr << "RSP acknowledgement-mode send failed\n";
        return 1;
    }
    std::string packet;
    std::string payload;
    if (!ackTransport.Receive(packet) || !GdbRspProtocol::ExtractPayload(packet, payload) ||
        payload != "S05" || ackTransport.PacketCount() != 2) {
        std::cerr << "RSP fragmented response was not reassembled\n";
        return 1;
    }

    std::string expectedQxfer;
    for (size_t i = 0; i < 2500; ++i) expectedQxfer += static_cast<char>('a' + i % 26);
    MockRspTransport qxferTransport(expectedQxfer);
    std::string actualQxfer;
    if (!qxferTransport.Open() || !qxferTransport.NegotiateNoAckMode() ||
        !ReadQXferObject(qxferTransport, "libraries", "", actualQxfer) ||
        actualQxfer != expectedQxfer) {
        std::cerr << "RSP no-ack negotiation or paginated qXfer failed\n";
        return 1;
    }

    const std::vector<uint8_t> elf = makeElfCore();
    const std::string elfData(elf.begin(), elf.end());
    std::istringstream validCore(elfData);
    BsdVmcoreInfo coreInfo{};
    std::string error;
    if (!ParseBsdVmcore(validCore, coreInfo, error) ||
        coreInfo.architecture != "x86_64" || coreInfo.loadSegmentCount != 1 ||
        coreInfo.noteSegmentCount != 1 || coreInfo.noteRecordCount != 1) {
        std::cerr << "valid BSD ELF core metadata was rejected: " << error << "\n";
        return 1;
    }
    std::istringstream truncatedCore(elfData.substr(0, 100));
    if (ParseBsdVmcore(truncatedCore, coreInfo, error)) {
        std::cerr << "truncated BSD ELF core was accepted\n";
        return 1;
    }
    return 0;
}

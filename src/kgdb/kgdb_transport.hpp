#pragma once

#include "kgdb_types.hpp"

#include <memory>
#include <string>

class IKgdbTransport {
public:
    virtual ~IKgdbTransport() = default;
    virtual bool Open() = 0;
    virtual void Close() = 0;
    virtual bool Send(const std::string& data) = 0;
    virtual bool Receive(std::string& data) = 0;
    virtual bool NegotiateNoAckMode() = 0;
    virtual bool IsConnected() const = 0;
};

class RspTransport : public IKgdbTransport {
public:
    bool Send(const std::string& data) override;
    bool Receive(std::string& data) override;
    bool NegotiateNoAckMode() override;

protected:
    virtual bool ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) = 0;
    virtual bool WriteRaw(const char* buffer, size_t size) = 0;
    void ResetProtocolState();

private:
    bool ReadByte(char& byte);
    bool ackMode_{true};
    bool noAckAttempted_{false};
    std::string buffered_;
};

class TcpTransport final : public RspTransport {
public:
    TcpTransport(std::string host, int port);
    ~TcpTransport() override;
    bool Open() override;
    void Close() override;
    bool IsConnected() const override;

private:
    bool ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) override;
    bool WriteRaw(const char* buffer, size_t size) override;
    std::string host_;
    int port_;
    SOCKET socket_{INVALID_SOCKET};
    bool connected_{false};
};

class HyperVPipeTransport final : public RspTransport {
public:
    explicit HyperVPipeTransport(std::string pipeName);
    ~HyperVPipeTransport() override;
    bool Open() override;
    void Close() override;
    bool IsConnected() const override;

private:
    bool ReadRaw(char* buffer, size_t capacity, size_t& bytesRead) override;
    bool WriteRaw(const char* buffer, size_t size) override;
    std::string pipeName_;
    HANDLE pipe_{INVALID_HANDLE_VALUE};
    bool connected_{false};
};

class GdbRspProtocol {
public:
    static std::string ComputeChecksum(const std::string& data);
    static std::string FormatPacket(const std::string& payload);
    static bool ExtractPayload(const std::string& packet, std::string& payload);
    static bool ParseGRegisters(const std::string& reply, CpuContext64& context);
};

bool ReadQXferObject(IKgdbTransport& transport, const std::string& object,
    const std::string& annex, std::string& contents, size_t maximumSize = 4 * 1024 * 1024);

#include "cng_crypto.hpp"
#include <limits>

static std::string statusText(const char* operation, NTSTATUS status) {
        std::ostringstream message;
        message << operation << " failed (status 0x" << std::hex
                << static_cast<uint32_t>(status) << ")";
        return message.str();
    }

static bool initializeHash(BCRYPT_ALG_HANDLE& algorithm, BCRYPT_HASH_HANDLE& hash,
                           std::vector<BYTE>& buffer, std::string& error) {
        NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0);
        if (status < 0) {
            error = statusText("BCryptOpenAlgorithmProvider", status);
            return false;
        }

        DWORD hashLength = 0, bytesReturned = 0;
        status = BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH, (PBYTE)&hashLength,
                                   sizeof(hashLength), &bytesReturned, 0);
        if (status < 0 || bytesReturned != sizeof(hashLength) || hashLength != 32) {
            error = status < 0 ? statusText("BCryptGetProperty", status) : "invalid SHA-256 hash length";
            NTSTATUS closeStatus = BCryptCloseAlgorithmProvider(algorithm, 0);
            if (closeStatus < 0) error += "; " + statusText("BCryptCloseAlgorithmProvider", closeStatus);
            algorithm = NULL;
            return false;
        }
        buffer.resize(hashLength);
        status = BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0);
        if (status < 0) {
            error = statusText("BCryptCreateHash", status);
            NTSTATUS closeStatus = BCryptCloseAlgorithmProvider(algorithm, 0);
            if (closeStatus < 0) error += "; " + statusText("BCryptCloseAlgorithmProvider", closeStatus);
            algorithm = NULL;
            return false;
        }
        return true;
    }

static std::string toHex(const std::vector<BYTE>& buffer) {
        std::ostringstream output;
        for (BYTE byte : buffer) output << std::hex << std::setw(2) << std::setfill('0') << (int)byte;
        return output.str();
    }

bool CngCrypto::calculateFileSha256(const fs::path& filePath, std::string& digest, std::string& error) {
        digest.clear();
        error.clear();
        std::error_code ec;
        if (!fs::is_regular_file(filePath, ec) || ec) {
            error = ec ? "cannot inspect file " + filePath.string() + ": " + ec.message()
                       : "not a regular file: " + filePath.string();
            return false;
        }
        BCRYPT_ALG_HANDLE hAlg = NULL;
        BCRYPT_HASH_HANDLE hHash = NULL;
        std::vector<BYTE> hashBuffer;
        if (!initializeHash(hAlg, hHash, hashBuffer, error)) return false;

        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open()) {
            error = "cannot open file for SHA-256: " + filePath.string();
            NTSTATUS destroyStatus = BCryptDestroyHash(hHash);
            NTSTATUS closeStatus = BCryptCloseAlgorithmProvider(hAlg, 0);
            if (destroyStatus < 0) error += "; " + statusText("BCryptDestroyHash", destroyStatus);
            if (closeStatus < 0) error += "; " + statusText("BCryptCloseAlgorithmProvider", closeStatus);
            return false;
        }

        char buffer[65536];
        while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
            NTSTATUS status = BCryptHashData(hHash, (PBYTE)buffer, (ULONG)file.gcount(), 0);
            if (status < 0) {
                error = statusText("BCryptHashData", status);
                break;
            }
        }

        if (error.empty() && file.bad()) error = "failed while reading file for SHA-256: " + filePath.string();
        NTSTATUS finishStatus = error.empty()
            ? BCryptFinishHash(hHash, hashBuffer.data(), static_cast<ULONG>(hashBuffer.size()), 0)
            : 0;
        if (error.empty() && finishStatus < 0) error = statusText("BCryptFinishHash", finishStatus);
        NTSTATUS destroyStatus = BCryptDestroyHash(hHash);
        NTSTATUS closeStatus = BCryptCloseAlgorithmProvider(hAlg, 0);
        if (error.empty() && destroyStatus < 0) error = statusText("BCryptDestroyHash", destroyStatus);
        if (error.empty() && closeStatus < 0) error = statusText("BCryptCloseAlgorithmProvider", closeStatus);
        if (!error.empty()) return false;
        digest = toHex(hashBuffer);
        return true;
    }

bool CngCrypto::calculateMemorySha256(const char* data, size_t len, std::string& digest, std::string& error) {
        digest.clear();
        error.clear();
        if ((!data && len != 0) || len > std::numeric_limits<ULONG>::max()) {
            error = "invalid memory buffer size for SHA-256";
            return false;
        }
        BCRYPT_ALG_HANDLE hAlg = NULL;
        BCRYPT_HASH_HANDLE hHash = NULL;
        std::vector<BYTE> hashBuffer;
        if (!initializeHash(hAlg, hHash, hashBuffer, error)) return false;

        if (len > 0) {
            NTSTATUS status = BCryptHashData(hHash, (PBYTE)data, static_cast<ULONG>(len), 0);
            if (status < 0) error = statusText("BCryptHashData", status);
        }
        NTSTATUS finishStatus = error.empty()
            ? BCryptFinishHash(hHash, hashBuffer.data(), static_cast<ULONG>(hashBuffer.size()), 0)
            : 0;
        if (error.empty() && finishStatus < 0) error = statusText("BCryptFinishHash", finishStatus);
        NTSTATUS destroyStatus = BCryptDestroyHash(hHash);
        NTSTATUS closeStatus = BCryptCloseAlgorithmProvider(hAlg, 0);
        if (error.empty() && destroyStatus < 0) error = statusText("BCryptDestroyHash", destroyStatus);
        if (error.empty() && closeStatus < 0) error = statusText("BCryptCloseAlgorithmProvider", closeStatus);
        if (!error.empty()) return false;
        digest = toHex(hashBuffer);
        return true;
    }

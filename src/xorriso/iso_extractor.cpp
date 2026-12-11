#include "iso_extractor.hpp"
#include "iso_format.hpp"
#include "win32_handle.hpp"
#include "xorriso_config.hpp"

namespace {
struct ExtractContext {
    HANDLE iso;
    uint64_t imageSize;
    fs::path targetRoot;
    std::set<uint64_t> visitedDirectories;
    bool joliet = false;
};

bool ReportIoError(const char* operation) {
    const DWORD error = GetLastError();
    std::cerr << "[-] " << operation << " failed (Win32 error " << error << ").\n";
    return false;
}

bool ReadAt(HANDLE file, uint64_t offset, void* data, size_t length) {
    LARGE_INTEGER position;
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return ReportIoError("seeking in image");
    auto* cursor = static_cast<uint8_t*>(data);
    size_t remaining = length;
    while (remaining != 0) {
        const DWORD chunk = static_cast<DWORD>((std::min)(remaining, static_cast<size_t>(UINT32_MAX)));
        DWORD read = 0;
        if (!ReadFile(file, cursor, chunk, &read, nullptr) || read != chunk) {
            if (GetLastError() == ERROR_SUCCESS) SetLastError(ERROR_READ_FAULT);
            return ReportIoError("reading image");
        }
        cursor += chunk;
        remaining -= chunk;
    }
    return true;
}

bool WriteAll(HANDLE file, const uint8_t* data, size_t length) {
    size_t remaining = length;
    while (remaining != 0) {
        const DWORD chunk = static_cast<DWORD>((std::min)(remaining, static_cast<size_t>(UINT32_MAX)));
        DWORD written = 0;
        if (!WriteFile(file, data, chunk, &written, nullptr) || written != chunk) {
            if (GetLastError() == ERROR_SUCCESS) SetLastError(ERROR_WRITE_FAULT);
            return ReportIoError("writing extracted file");
        }
        data += chunk;
        remaining -= chunk;
    }
    return true;
}

bool ExtentInImage(const ExtractContext& context, uint32_t extent, uint32_t length) {
    const uint64_t offset = static_cast<uint64_t>(extent) * ISO_SECTOR_SIZE;
    return offset <= context.imageSize && static_cast<uint64_t>(length) <= context.imageSize - offset;
}

bool EnsureSafeDirectory(const ExtractContext& context, const fs::path& path) {
    std::error_code error;
    fs::create_directories(path, error);
    if (error) {
        std::cerr << "[-] Cannot create directory " << path.string() << ": " << error.message() << "\n";
        return false;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return ReportIoError("querying extraction directory");
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        std::cerr << "[-] Refusing to extract through a reparse point: " << path.string() << "\n";
        return false;
    }
    const fs::path absolutePath = fs::weakly_canonical(path, error);
    const fs::path root = fs::weakly_canonical(context.targetRoot, error);
    if (error) return false;
    auto rootIt = root.begin();
    for (auto pathIt = absolutePath.begin(); rootIt != root.end(); ++rootIt, ++pathIt) {
        if (pathIt == absolutePath.end() || *rootIt != *pathIt) {
            std::cerr << "[-] Extraction target escaped the configured output directory.\n";
            return false;
        }
    }
    return true;
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring output(static_cast<size_t>(count), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
            static_cast<int>(text.size()), output.data(), count)) return {};
    return output;
}

std::wstring JolietToWide(const uint8_t* data, size_t length) {
    std::wstring output;
    if (length % 2 != 0) return output;
    output.reserve(length / 2);
    for (size_t i = 0; i < length; i += 2) {
        const uint16_t unit = (static_cast<uint16_t>(data[i]) << 8) | data[i + 1];
        if (unit >= 0xd800 && unit <= 0xdbff) {
            if (i + 2 >= length) return {};
            const uint16_t low = (static_cast<uint16_t>(data[i + 2]) << 8) | data[i + 3];
            if (low < 0xdc00 || low > 0xdfff) return {};
            output.push_back(static_cast<wchar_t>(unit));
            output.push_back(static_cast<wchar_t>(low));
            i += 2;
            continue;
        }
        if (unit >= 0xdc00 && unit <= 0xdfff) return {};
        output.push_back(static_cast<wchar_t>(unit));
    }
    return output;
}

bool SafeFilename(std::wstring input, std::wstring& output) {
    const size_t version = input.find(L';');
    output = input.substr(0, version);
    if (output.empty() || output == L"." || output == L".." ||
        output.find(L'/') != std::wstring::npos || output.find(L'\\') != std::wstring::npos ||
        output.find(L':') != std::wstring::npos) {
        return false;
    }
    for (const wchar_t ch : output) {
        if (ch < 32 || ch == 127 || ch == ';') return false;
    }
    return true;
}

bool RockRidgeName(const IsoDirRecordHeader* record, const uint8_t* rawRecord,
                   std::wstring& name) {
    const size_t nameEnd = sizeof(IsoDirRecordHeader) + record->name_len;
    const size_t useStart = nameEnd + (record->name_len % 2 == 0 ? 1 : 0);
    if (useStart >= record->length) return false;
    size_t cursor = useStart;
    while (cursor + 4 <= record->length) {
        const uint8_t* entry = rawRecord + cursor;
        const uint8_t length = entry[2];
        if (length < 4 || cursor + length > record->length) break;
        if (entry[0] == 'N' && entry[1] == 'M' && length >= 5) {
            const uint8_t flags = entry[4];
            if ((flags & 0x06) != 0) return false;
            std::string utf8(reinterpret_cast<const char*>(entry + 5), length - 5);
            name = Utf8ToWide(utf8);
            return !name.empty();
        }
        cursor += length;
    }
    return false;
}

bool ExtractDirectoryImpl(ExtractContext& context, uint32_t extent, uint32_t length,
                          const fs::path& target, unsigned depth) {
    if (depth > 128) {
        std::cerr << "[-] ISO directory nesting exceeds 128 levels.\n";
        return false;
    }
    if (!context.visitedDirectories.insert(static_cast<uint64_t>(extent)).second) {
        std::cerr << "[-] ISO directory graph contains a cycle at sector " << extent << ".\n";
        return false;
    }
    if (!ExtentInImage(context, extent, length) || length == 0) {
        std::cerr << "[-] Directory extent lies outside the image or is empty.\n";
        return false;
    }
    if (length > 128 * 1024 * 1024) {
        std::cerr << "[-] Directory record data exceeds the supported 128 MiB parsing limit.\n";
        return false;
    }
    if (!EnsureSafeDirectory(context, target)) return false;

    std::vector<uint8_t> directory(length);
    if (!ReadAt(context.iso, static_cast<uint64_t>(extent) * ISO_SECTOR_SIZE,
                directory.data(), directory.size())) return false;

    size_t cursor = 0;
    while (cursor < directory.size()) {
        if (directory[cursor] == 0) {
            const size_t remainingInSector = ISO_SECTOR_SIZE - (cursor % ISO_SECTOR_SIZE);
            if (remainingInSector > directory.size() - cursor) {
                cursor = directory.size();
                break;
            }
            cursor += remainingInSector;
            continue;
        }
        if (directory.size() - cursor < sizeof(IsoDirRecordHeader)) {
            std::cerr << "[-] Truncated ISO directory record.\n";
            return false;
        }
        const auto* record = reinterpret_cast<const IsoDirRecordHeader*>(directory.data() + cursor);
        if (cursor + record->length > directory.size() || record->length < sizeof(IsoDirRecordHeader) ||
            record->name_len > record->length - sizeof(IsoDirRecordHeader) ||
            !record->extent_lba.valid() || !record->data_length.valid() ||
            !record->volume_sequence_number.valid()) {
            std::cerr << "[-] Malformed ISO directory record at directory byte " << cursor << ".\n";
            return false;
        }
        const std::string rawName(reinterpret_cast<const char*>(
            directory.data() + cursor + sizeof(IsoDirRecordHeader)), record->name_len);
        if (record->data_length.lsb != 0 &&
            !ExtentInImage(context, record->extent_lba.lsb, record->data_length.lsb)) {
            std::cerr << "[-] File extent lies outside the ISO image.\n";
            return false;
        }

        if (rawName != std::string(1, '\0') && rawName != std::string(1, '\1')) {
            std::wstring filename;
            std::wstring candidate = context.joliet
                ? JolietToWide(reinterpret_cast<const uint8_t*>(rawName.data()), rawName.size())
                : Utf8ToWide(rawName);
            if (!context.joliet && RockRidgeName(record,
                    directory.data() + cursor, candidate)) {
                // Prefer the Rock Ridge alternate name when present.
            }
            if (!SafeFilename(candidate, filename)) {
                std::cerr << "[-] Unsafe or unsupported filename in ISO directory record.\n";
                return false;
            }
            const fs::path destination = target / filename;
            if ((record->file_flags & 0x02) != 0) {
                if (!ExtractDirectoryImpl(context, record->extent_lba.lsb, record->data_length.lsb,
                                          destination, depth + 1)) return false;
            } else {
                const DWORD existing = GetFileAttributesW(destination.c_str());
                if (existing != INVALID_FILE_ATTRIBUTES && (existing & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                    std::cerr << "[-] Refusing to overwrite a reparse point.\n";
                    return false;
                }
                Win32Handle output(CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
                if (!output.isValid()) return ReportIoError("creating extracted file");
                std::vector<uint8_t> buffer(IO_BUFFER_SIZE);
                uint64_t remaining = record->data_length.lsb;
                uint64_t fileOffset = static_cast<uint64_t>(record->extent_lba.lsb) * ISO_SECTOR_SIZE;
                while (remaining != 0) {
                    const size_t chunk = static_cast<size_t>((std::min)(
                        remaining, static_cast<uint64_t>(buffer.size())));
                    if (!ReadAt(context.iso, fileOffset, buffer.data(), chunk) ||
                        !WriteAll(output, buffer.data(), chunk)) return false;
                    remaining -= chunk;
                    fileOffset += chunk;
                }
                if (!FlushFileBuffers(output)) return ReportIoError("flushing extracted file");
            }
        }
        cursor += record->length;
    }
    return true;
}
}

bool IsoExtractor::ExtractDirectory(HANDLE hIso, UINT32 lba, UINT32 length, const fs::path& targetDir) {
    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(hIso, &fileSize)) return ReportIoError("querying ISO image size");
    std::error_code error;
    ExtractContext context{hIso, static_cast<uint64_t>(fileSize.QuadPart),
        fs::absolute(targetDir, error), {}, false};
    if (error) return false;
    return ExtractDirectoryImpl(context, lba, length, context.targetRoot, 0);
}

bool IsoExtractor::Extract(const XorrisoConfig& cfg) {
    Win32Handle image(CreateFileW(cfg.isoPath.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!image.isValid()) return ReportIoError("opening input image");

    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(image, &fileSize) || fileSize.QuadPart < static_cast<LONGLONG>(ISO_PVD_OFFSET + sizeof(IsoPrimaryVolumeDescriptor))) {
        std::cerr << "[-] Input is too small to contain an ISO-9660 volume descriptor.\n";
        return false;
    }
    IsoPrimaryVolumeDescriptor pvd{};
    bool foundPrimary = false;
    bool foundJoliet = false;
    IsoPrimaryVolumeDescriptor selected{};
    for (unsigned sector = 0; sector < 64; ++sector) {
        IsoPrimaryVolumeDescriptor descriptor{};
        const uint64_t offset = ISO_PVD_OFFSET + static_cast<uint64_t>(sector) * ISO_SECTOR_SIZE;
        if (offset + sizeof(descriptor) > static_cast<uint64_t>(fileSize.QuadPart) ||
            !ReadAt(image, offset, &descriptor, sizeof(descriptor))) break;
        if (descriptor.type == 255 && std::memcmp(descriptor.id, "CD001", 5) == 0) break;
        if (std::memcmp(descriptor.id, "CD001", 5) != 0 || descriptor.version != 1) continue;
        if (descriptor.type == 1 && !foundPrimary) {
            pvd = descriptor;
            selected = descriptor;
            foundPrimary = true;
        } else if (descriptor.type == 2 && std::memcmp(descriptor.unused3, "%/E", 3) == 0) {
            selected = descriptor;
            foundJoliet = true;
        }
    }
    if (!foundPrimary ||
        !selected.logical_block_size.valid() || selected.logical_block_size.lsb != ISO_SECTOR_SIZE ||
        !selected.volume_space_size.valid()) {
        std::cerr << "[-] Input is not a supported ISO-9660 image.\n";
        return false;
    }
    if (static_cast<uint64_t>(selected.volume_space_size.lsb) * ISO_SECTOR_SIZE >
        static_cast<uint64_t>(fileSize.QuadPart)) {
        std::cerr << "[-] ISO volume size exceeds the image file size.\n";
        return false;
    }
    auto* root = reinterpret_cast<IsoDirRecordHeader*>(selected.root_directory_record);
    if (root->length != sizeof(pvd.root_directory_record) ||
        !root->extent_lba.valid() || !root->data_length.valid() ||
        (root->file_flags & 0x02) == 0) {
        std::cerr << "[-] Primary volume descriptor contains an invalid root directory.\n";
        return false;
    }

    std::error_code error;
    const fs::path finalTarget = fs::absolute(cfg.extractDir, error);
    if (error) return false;
    if (fs::exists(finalTarget)) {
        std::cerr << "[-] Extraction target already exists; refusing a non-atomic merge.\n";
        return false;
    }
    const fs::path staging = finalTarget.parent_path() /
        (finalTarget.filename().wstring() + L".xorriso-" +
         std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    std::error_code removeError;
    fs::remove_all(staging, removeError);
    ExtractContext context{image, static_cast<uint64_t>(fileSize.QuadPart),
        staging, {}, foundJoliet};
    const bool result = ExtractDirectoryImpl(context, root->extent_lba.lsb,
        root->data_length.lsb, context.targetRoot, 0);
    if (!result) {
        fs::remove_all(staging, removeError);
        return false;
    }
    if (!MoveFileExW(staging.c_str(), finalTarget.c_str(), MOVEFILE_WRITE_THROUGH)) {
        const bool report = ReportIoError("promoting staged extraction");
        fs::remove_all(staging, removeError);
        return report;
    }
    return true;
}

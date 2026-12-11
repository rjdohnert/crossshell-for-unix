#include "iso_builder.hpp"
#include "iso_codec.hpp"
#include "iso_format.hpp"
#include "win32_handle.hpp"
#include "xorriso_config.hpp"

namespace {
struct Node {
    fs::path path;
    std::string isoName;
    std::vector<uint8_t> jolietName;
    std::wstring originalName;
    std::string originalUtf8;
    uint32_t extent = 0;
    uint32_t dataLength = 0;
    uint32_t jolietExtent = 0;
    uint32_t jolietDataLength = 0;
    uint64_t fileSize = 0;
    uint16_t parent = 1;
    uint16_t directoryNumber = 0;
    bool directory = false;
    std::vector<size_t> children;
};

bool ReportWin32(const char* operation) {
    const DWORD error = GetLastError();
    std::cerr << "[-] " << operation << " failed (Win32 error " << error << ").\n";
    return false;
}

bool WriteAll(HANDLE file, const void* data, size_t length) {
    const auto* cursor = static_cast<const uint8_t*>(data);
    size_t remaining = length;
    while (remaining != 0) {
        const DWORD chunk = static_cast<DWORD>((std::min)(remaining, static_cast<size_t>(UINT32_MAX)));
        DWORD written = 0;
        if (!WriteFile(file, cursor, chunk, &written, nullptr) || written != chunk) {
            return ReportWin32("write");
        }
        cursor += chunk;
        remaining -= chunk;
    }
    return true;
}

uint64_t SectorsFor(uint64_t length) {
    return (length + ISO_SECTOR_SIZE - 1) / ISO_SECTOR_SIZE;
}

std::string IsoName(const fs::path& path, bool directory, int level, std::set<std::string>& used) {
    std::string value = path.filename().string();
    for (char& ch : value) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || (ch == '.' && !directory))) {
            ch = '_';
        }
    }
    while (!value.empty() && value.back() == '.') value.pop_back();
    while (!value.empty() && value.front() == '.') value.erase(value.begin());
    if (value.empty()) value = "_";

    size_t maxLength = directory ? (level == 1 ? 8u : 31u) : 28u;
    if (!directory && level == 1) {
        const size_t dot = value.find_last_of('.');
        std::string stem = dot == std::string::npos ? value : value.substr(0, dot);
        std::string extension = dot == std::string::npos ? std::string() : value.substr(dot + 1);
        if (stem.length() > 8) stem.resize(8);
        if (extension.length() > 3) extension.resize(3);
        value = stem;
        if (!extension.empty()) value += "." + extension;
        maxLength = 12;
    } else if (value.length() > maxLength) {
        value.resize(maxLength);
    }
    if (!directory) value += ";1";
    if (used.insert(value).second) return value;

    for (unsigned suffix = 1; suffix < 10000; ++suffix) {
        std::string extension = directory ? std::string() : ";1";
        const std::string base = directory ? value : value.substr(0, value.size() - 2);
        std::string stem = base;
        const std::string tag = "_" + std::to_string(suffix);
        std::string fileExtension;
        if (!directory && level == 1) {
            const size_t dot = stem.find_last_of('.');
            if (dot != std::string::npos) {
                fileExtension = stem.substr(dot);
                stem.resize(dot);
            }
        }
        const size_t retainedExtension = level == 1 ? fileExtension.length() : 0;
        const size_t capacity = maxLength > tag.length() + retainedExtension
            ? maxLength - tag.length() - retainedExtension : 0;
        if (stem.length() > capacity) stem.resize(capacity);
        const std::string candidate = stem + tag + fileExtension + extension;
        if (used.insert(candidate).second) return candidate;
    }
    throw std::runtime_error("unable to create a unique ISO filename");
}

IsoDateTimeDir RecordingTime() {
    SYSTEMTIME time{};
    GetSystemTime(&time);
    return {
        static_cast<uint8_t>(time.wYear - 1900),
        static_cast<uint8_t>(time.wMonth),
        static_cast<uint8_t>(time.wDay),
        static_cast<uint8_t>(time.wHour),
        static_cast<uint8_t>(time.wMinute),
        static_cast<uint8_t>(time.wSecond),
        0
    };
}

void SetPvdTime(IsoDateTimePVD& target, bool empty) {
    if (empty) {
        std::memset(&target, '0', sizeof(target));
        target.gmt_offset = 0;
        return;
    }
    SYSTEMTIME time{};
    GetSystemTime(&time);
    char text[18];
    std::snprintf(text, sizeof(text), "%04u%02u%02u%02u%02u%02u%02u",
        time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
        static_cast<unsigned>(time.wMilliseconds / 10));
    std::memcpy(target.year, text, 16);
    target.gmt_offset = 0;
}

void PadCopyJoliet(char* destination, const std::string& source, size_t maxBytes) {
    for (size_t i = 0; i + 1 < maxBytes; i += 2) {
        destination[i] = 0;
        destination[i + 1] = ' ';
    }
    const size_t units = (std::min)(source.size(), maxBytes / 2);
    for (size_t i = 0; i < units; ++i) {
        destination[i * 2] = 0;
        destination[i * 2 + 1] = source[i];
    }
}

size_t DirectoryRecordLength(const std::vector<uint8_t>& name, size_t systemUseLength = 0) {
    size_t length = 33 + name.size() + (name.size() % 2 == 0 ? 1 : 0) + systemUseLength;
    return (length & 1u) != 0 ? length + 1 : length;
}

std::vector<uint8_t> AsBytes(const std::string& value) {
    return std::vector<uint8_t>(value.begin(), value.end());
}

std::vector<uint8_t> JolietName(const fs::path& path, bool directory) {
    std::wstring value = path.filename().wstring();
    const size_t limit = directory ? 64 : 62;
    if (value.length() > limit) {
        value.resize(limit);
        const wchar_t last = value.back();
        if (last >= 0xd800 && last <= 0xdbff) value.pop_back();
    }
    std::vector<uint8_t> result;
    result.reserve((value.length() + (directory ? 0 : 2)) * 2);
    for (const wchar_t ch : value) {
        const uint16_t code = static_cast<uint16_t>(ch);
        result.push_back(static_cast<uint8_t>(code >> 8));
        result.push_back(static_cast<uint8_t>(code));
    }
    if (!directory) {
        result.push_back(0);
        result.push_back(static_cast<uint8_t>(';'));
        result.push_back(0);
        result.push_back(static_cast<uint8_t>('1'));
    }
    return result;
}

std::string ToUtf8(const std::wstring& text) {
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (count <= 0) return {};
    std::string output(static_cast<size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), output.data(), count, nullptr, nullptr);
    if (output.size() <= 240) return output;
    output.resize(240);
    while (!output.empty() && (static_cast<unsigned char>(output.back()) & 0xc0) == 0x80) {
        output.pop_back();
    }
    if (!output.empty() && (static_cast<unsigned char>(output.back()) & 0x80) != 0) {
        output.pop_back();
    }
    return output;
}

size_t RockRidgeNameLength(const Node& node) {
    return node.originalUtf8.empty() ? 0 : 5 + node.originalUtf8.size();
}

std::vector<uint8_t> RockRidgeRootEntries() {
    std::vector<uint8_t> entries;
    entries.insert(entries.end(), {'S', 'P', 7, 1, 0xBE, 0xEF, 0});
    const std::string identifier = "RRIP_1991A";
    const std::string description = "THE ROCK RIDGE INTERCHANGE PROTOCOL";
    const std::string source = "IEEE_P1282";
    entries.insert(entries.end(), {'E', 'R',
        static_cast<uint8_t>(8 + identifier.size() + description.size() + source.size()), 1,
        static_cast<uint8_t>(identifier.size()), static_cast<uint8_t>(description.size()),
        static_cast<uint8_t>(source.size()), 1});
    entries.insert(entries.end(), identifier.begin(), identifier.end());
    entries.insert(entries.end(), description.begin(), description.end());
    entries.insert(entries.end(), source.begin(), source.end());
    if (entries.size() % 2 != 0) entries.push_back(0);
    return entries;
}

size_t RockRidgeRootLength() {
    return RockRidgeRootEntries().size();
}

size_t RecordsLength(const Node& directoryNode, const std::vector<size_t>& children,
                     const std::vector<Node>& nodes, bool joliet, bool root) {
    const std::vector<uint8_t> dot(1, 0);
    const std::vector<uint8_t> dotdot(1, 1);
    const size_t dotSystemUse = joliet ? 0 :
        root ? RockRidgeRootLength() : RockRidgeNameLength(directoryNode);
    size_t length = DirectoryRecordLength(dot, dotSystemUse) +
        DirectoryRecordLength(dotdot);
    for (const size_t childIndex : children) {
        const Node& child = nodes[childIndex];
        const auto& name = joliet ? child.jolietName : AsBytes(child.isoName);
        const size_t recordLength = DirectoryRecordLength(name, joliet ? 0 : RockRidgeNameLength(child));
        const size_t sectorUsed = length % ISO_SECTOR_SIZE;
        if (sectorUsed + recordLength > ISO_SECTOR_SIZE) {
            length += ISO_SECTOR_SIZE - sectorUsed;
        }
        length += recordLength;
    }
    return length;
}

void AppendEndian(std::vector<uint8_t>& bytes, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<uint8_t>(value >> shift));
    }
}

void AppendBigEndian(std::vector<uint8_t>& bytes, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        bytes.push_back(static_cast<uint8_t>(value >> shift));
    }
}

void AppendPathRecord(std::vector<uint8_t>& bytes, const Node& node, uint16_t parent,
                      bool bigEndian, bool joliet) {
    const auto name = joliet ? node.jolietName : AsBytes(node.isoName);
    const auto extent = joliet ? node.jolietExtent : node.extent;
    bytes.push_back(static_cast<uint8_t>(name.size()));
    bytes.push_back(0);
    if (bigEndian) {
        AppendBigEndian(bytes, extent);
    } else {
        AppendEndian(bytes, extent);
    }
    const uint8_t parentBytes[] = {
        static_cast<uint8_t>(bigEndian ? parent >> 8 : parent),
        static_cast<uint8_t>(bigEndian ? parent : parent >> 8)
    };
    bytes.insert(bytes.end(), parentBytes, parentBytes + 2);
    bytes.insert(bytes.end(), name.begin(), name.end());
    if (name.size() % 2 != 0) bytes.push_back(0);
}

void PutRecord(std::vector<uint8_t>& directory, size_t& cursor, const Node& node,
               const std::vector<uint8_t>& name, bool directoryFlag, bool joliet,
               bool rootDot = false) {
    const size_t systemUseLength = joliet ? 0 :
        rootDot ? RockRidgeRootLength() : RockRidgeNameLength(node);
    const size_t length = DirectoryRecordLength(name, systemUseLength);
    if (cursor % ISO_SECTOR_SIZE + length > ISO_SECTOR_SIZE) {
        cursor += ISO_SECTOR_SIZE - cursor % ISO_SECTOR_SIZE;
    }
    directory.resize((std::max)(directory.size(), cursor + length), 0);
    auto* record = reinterpret_cast<IsoDirRecordHeader*>(directory.data() + cursor);
    record->length = static_cast<uint8_t>(length);
    record->extent_lba.set(joliet && node.directory ? node.jolietExtent : node.extent);
    record->data_length.set(node.directory && joliet ? node.jolietDataLength :
        node.directory ? node.dataLength : static_cast<uint32_t>(node.fileSize));
    record->date = RecordingTime();
    record->file_flags = directoryFlag ? 0x02 : 0;
    record->volume_sequence_number.set(1);
    record->name_len = static_cast<uint8_t>(name.size());
    std::memcpy(directory.data() + cursor + sizeof(IsoDirRecordHeader), name.data(), name.size());
    if (!joliet && systemUseLength != 0) {
        size_t use = cursor + sizeof(IsoDirRecordHeader) + name.size();
        if (name.size() % 2 == 0) ++use;
        auto* systemUse = directory.data() + use;
        if (rootDot) {
            const auto entries = RockRidgeRootEntries();
            std::memcpy(systemUse, entries.data(), entries.size());
        } else {
            auto* nm = systemUse;
            nm[0] = 'N'; nm[1] = 'M';
            nm[2] = static_cast<uint8_t>(node.originalUtf8.size() + 5);
            nm[3] = 1;
            nm[4] = 0;
            std::memcpy(nm + 5, node.originalUtf8.data(), node.originalUtf8.size());
        }
    }
    cursor += length;
}

void BuildDirectoryData(std::vector<Node>& nodes, size_t nodeIndex,
                        std::vector<uint8_t>& directory, bool joliet) {
    Node& node = nodes[nodeIndex];
    directory.assign(static_cast<size_t>(SectorsFor(
        joliet ? node.jolietDataLength : node.dataLength)) * ISO_SECTOR_SIZE, 0);
    size_t cursor = 0;
    PutRecord(directory, cursor, node, std::vector<uint8_t>(1, 0), true, joliet, nodeIndex == 0);
    PutRecord(directory, cursor, nodes[node.parent], std::vector<uint8_t>(1, 1), true, joliet);
    for (const size_t childIndex : node.children) {
        PutRecord(directory, cursor, nodes[childIndex],
            joliet ? nodes[childIndex].jolietName : AsBytes(nodes[childIndex].isoName),
            nodes[childIndex].directory, joliet);
    }
}

void PutRootRecord(IsoPrimaryVolumeDescriptor& pvd, const Node& root, bool joliet) {
    uint8_t* data = pvd.root_directory_record;
    std::memset(data, 0, sizeof(pvd.root_directory_record));
    auto* record = reinterpret_cast<IsoDirRecordHeader*>(data);
    record->length = 34;
    record->extent_lba.set(joliet ? root.jolietExtent : root.extent);
    record->data_length.set(joliet ? root.jolietDataLength : root.dataLength);
    record->date = RecordingTime();
    record->file_flags = 0x02;
    record->volume_sequence_number.set(1);
    record->name_len = 1;
}

bool IsInside(const fs::path& parent, const fs::path& child) {
    std::error_code error;
    const fs::path normalizedParent = fs::weakly_canonical(parent, error);
    if (error) return false;
    error.clear();
    const fs::path normalizedChild = fs::absolute(child, error);
    if (error) return false;
    auto parentIt = normalizedParent.begin();
    auto childIt = normalizedChild.begin();
    for (; parentIt != normalizedParent.end(); ++parentIt, ++childIt) {
        if (childIt == normalizedChild.end() || *parentIt != *childIt) return false;
    }
    return true;
}

bool CollectTree(std::vector<Node>& nodes, size_t nodeIndex, int level) {
    std::vector<fs::directory_entry> entries;
    try {
        for (const auto& entry : fs::directory_iterator(nodes[nodeIndex].path)) entries.push_back(entry);
    } catch (const std::exception& ex) {
        std::cerr << "[-] Cannot enumerate " << nodes[nodeIndex].path.string() << ": " << ex.what() << "\n";
        return false;
    }
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return left.path().filename().wstring() < right.path().filename().wstring();
    });
    std::set<std::string> used;
    for (const auto& entry : entries) {
        const DWORD attributes = GetFileAttributesW(entry.path().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) return ReportWin32("GetFileAttributesW");
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            std::cerr << "[-] Reparse points are not supported: " << entry.path().string() << "\n";
            return false;
        }
        std::error_code error;
        const bool directory = entry.is_directory(error);
        const bool regular = entry.is_regular_file(error);
        if (error || (!directory && !regular)) {
            std::cerr << "[-] Unsupported filesystem entry: " << entry.path().string() << "\n";
            return false;
        }
        Node child;
        child.path = entry.path();
        child.originalName = entry.path().filename().wstring();
        child.originalUtf8 = ToUtf8(child.originalName);
        child.isoName = IsoName(entry.path(), directory, level, used);
        child.jolietName = JolietName(entry.path(), directory);
        child.directory = directory;
        child.parent = static_cast<uint16_t>(nodeIndex);
        if (!directory) {
            child.fileSize = entry.file_size(error);
            if (error || child.fileSize > ISO_MAX_FILE_SIZE) {
                std::cerr << "[-] File is unreadable or exceeds ISO-9660's 32-bit size: "
                          << entry.path().string() << "\n";
                return false;
            }
            child.dataLength = static_cast<uint32_t>(child.fileSize);
        }
        const size_t childIndex = nodes.size();
        nodes[nodeIndex].children.push_back(childIndex);
        nodes.push_back(std::move(child));
        if (directory && !CollectTree(nodes, childIndex, level)) return false;
    }
    return true;
}
}

bool IsoBuilder::Build(const XorrisoConfig& cfg) {
    std::error_code error;
    if (!fs::is_directory(cfg.sourceDir, error) || error) {
        std::cerr << "[-] Source is not a readable directory: " << fs::path(cfg.sourceDir).string() << "\n";
        return false;
    }
    if (IsInside(cfg.sourceDir, cfg.isoPath)) {
        std::cerr << "[-] Output image must not be created inside the source directory.\n";
        return false;
    }
    if (cfg.volumeID.empty() || cfg.volumeID.length() > 32) {
        std::cerr << "[-] Volume identifier must contain 1 to 32 characters.\n";
        return false;
    }
    std::string normalizedVolume = cfg.volumeID;
    for (char& ch : normalizedVolume) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_')) ch = '_';
    }

    std::vector<Node> nodes(1);
    nodes[0].path = cfg.sourceDir;
    nodes[0].isoName = std::string(1, '\0');
    nodes[0].jolietName = std::vector<uint8_t>(1, 0);
    nodes[0].directory = true;
    nodes[0].parent = 0;
    try {
        if (!CollectTree(nodes, 0, cfg.isoLevel)) return false;
    } catch (const std::exception& ex) {
        std::cerr << "[-] Source-tree validation failed: " << ex.what() << "\n";
        return false;
    }
    if (nodes.size() > UINT16_MAX) {
        std::cerr << "[-] Too many directory entries for ISO-9660 path table numbering.\n";
        return false;
    }

    std::vector<uint8_t> littlePath;
    std::vector<uint8_t> bigPath;
    std::vector<uint8_t> jolietLittlePath;
    std::vector<uint8_t> jolietBigPath;
    uint64_t cursor = ISO_SYSTEM_AREA_SECTORS + 3;

    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        const size_t rawLength = RecordsLength(nodes[i], nodes[i].children, nodes, false, i == 0);
        const size_t jolietLength = RecordsLength(nodes[i], nodes[i].children, nodes, true, i == 0);
        if (rawLength > ISO_MAX_FILE_SIZE || jolietLength > ISO_MAX_FILE_SIZE) {
            std::cerr << "[-] A directory is too large for ISO-9660.\n";
            return false;
        }
        nodes[i].dataLength = static_cast<uint32_t>(SectorsFor(rawLength) * ISO_SECTOR_SIZE);
        nodes[i].jolietDataLength =
            static_cast<uint32_t>(SectorsFor(jolietLength) * ISO_SECTOR_SIZE);
    }

    uint16_t directoryNumber = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        nodes[i].directoryNumber = ++directoryNumber;
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        const uint16_t parentNumber = i == 0 ? 1 : nodes[nodes[i].parent].directoryNumber;
        AppendPathRecord(littlePath, nodes[i], parentNumber, false, false);
        AppendPathRecord(bigPath, nodes[i], parentNumber, true, false);
        AppendPathRecord(jolietLittlePath, nodes[i], parentNumber, false, true);
        AppendPathRecord(jolietBigPath, nodes[i], parentNumber, true, true);
    }

    const uint32_t pathSectors = static_cast<uint32_t>(SectorsFor(littlePath.size()));
    const uint32_t jolietPathSectors =
        static_cast<uint32_t>(SectorsFor(jolietLittlePath.size()));
    if (littlePath.size() != bigPath.size() ||
        jolietLittlePath.size() != jolietBigPath.size() ||
        pathSectors > UINT16_MAX || jolietPathSectors > UINT16_MAX) {
        std::cerr << "[-] ISO path table is invalid or too large.\n";
        return false;
    }
    cursor += (pathSectors + jolietPathSectors) * 2;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        if (cursor > UINT32_MAX) {
            std::cerr << "[-] Image layout exceeds ISO-9660's 32-bit sector address space.\n";
            return false;
        }
        nodes[i].extent = static_cast<uint32_t>(cursor);
        cursor += SectorsFor(nodes[i].dataLength);
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        if (cursor > UINT32_MAX) {
            std::cerr << "[-] Image layout exceeds ISO-9660's 32-bit sector address space.\n";
            return false;
        }
        nodes[i].jolietExtent = static_cast<uint32_t>(cursor);
        cursor += SectorsFor(nodes[i].jolietDataLength);
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].directory) continue;
        if (nodes[i].fileSize == 0) {
            nodes[i].extent = 0;
        } else {
            if (cursor > UINT32_MAX) {
                std::cerr << "[-] Image layout exceeds ISO-9660's 32-bit sector address space.\n";
                return false;
            }
            nodes[i].extent = static_cast<uint32_t>(cursor);
            cursor += SectorsFor(nodes[i].fileSize);
        }
    }
    if (cursor > UINT32_MAX) {
        std::cerr << "[-] Image layout exceeds ISO-9660 capacity.\n";
        return false;
    }

    littlePath.clear();
    bigPath.clear();
    jolietLittlePath.clear();
    jolietBigPath.clear();
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        const uint16_t parentNumber = i == 0 ? 1 : nodes[nodes[i].parent].directoryNumber;
        AppendPathRecord(littlePath, nodes[i], parentNumber, false, false);
        AppendPathRecord(bigPath, nodes[i], parentNumber, true, false);
        AppendPathRecord(jolietLittlePath, nodes[i], parentNumber, false, true);
        AppendPathRecord(jolietBigPath, nodes[i], parentNumber, true, true);
    }

    Win32Handle output(CreateFileW(cfg.isoPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!output.isValid()) return ReportWin32("opening the output image");

    std::vector<uint8_t> systemArea(static_cast<size_t>(ISO_SYSTEM_AREA_SECTORS) * ISO_SECTOR_SIZE, 0);
    IsoPrimaryVolumeDescriptor pvd{};
    std::memset(pvd.volume_set_id, ' ', sizeof(pvd.volume_set_id));
    std::memset(pvd.publisher_id, ' ', sizeof(pvd.publisher_id));
    std::memset(pvd.data_preparer_id, ' ', sizeof(pvd.data_preparer_id));
    std::memset(pvd.application_id, ' ', sizeof(pvd.application_id));
    std::memset(pvd.copyright_file_id, ' ', sizeof(pvd.copyright_file_id));
    std::memset(pvd.abstract_file_id, ' ', sizeof(pvd.abstract_file_id));
    std::memset(pvd.bibliographic_file_id, ' ', sizeof(pvd.bibliographic_file_id));
    pvd.type = 1;
    std::memcpy(pvd.id, "CD001", 5);
    pvd.version = 1;
    IsoCodec::PadCopy(pvd.system_id, "CROSSSHELL_WIN32", 32);
    IsoCodec::PadCopy(pvd.volume_id, normalizedVolume, 32);
    pvd.volume_space_size.set(static_cast<uint32_t>(cursor));
    pvd.volume_set_size.set(1);
    pvd.volume_sequence_number.set(1);
    pvd.logical_block_size.set(static_cast<uint16_t>(ISO_SECTOR_SIZE));
    pvd.path_table_size.set(static_cast<uint32_t>(littlePath.size()));
    pvd.type_l_path_table = ISO_SYSTEM_AREA_SECTORS + 3;
    pvd.type_m_path_table = _byteswap_ulong(pvd.type_l_path_table + pathSectors);
    pvd.file_structure_version = 1;
    SetPvdTime(pvd.creation_date, false);
    SetPvdTime(pvd.modification_date, false);
    SetPvdTime(pvd.expiration_date, true);
    SetPvdTime(pvd.effective_date, false);
    PutRootRecord(pvd, nodes[0], false);

    IsoPrimaryVolumeDescriptor svd = pvd;
    svd.type = 2;
    std::memset(svd.unused3, ' ', sizeof(svd.unused3));
    std::memcpy(svd.unused3, "%/E", 3);
    PadCopyJoliet(svd.system_id, "CROSSSHELL_WIN32", sizeof(svd.system_id));
    PadCopyJoliet(svd.volume_id, normalizedVolume, sizeof(svd.volume_id));
    PadCopyJoliet(svd.volume_set_id, "", sizeof(svd.volume_set_id));
    PadCopyJoliet(svd.publisher_id, "", sizeof(svd.publisher_id));
    PadCopyJoliet(svd.data_preparer_id, "", sizeof(svd.data_preparer_id));
    PadCopyJoliet(svd.application_id, "", sizeof(svd.application_id));
    svd.path_table_size.set(static_cast<uint32_t>(jolietLittlePath.size()));
    svd.type_l_path_table = ISO_SYSTEM_AREA_SECTORS + 3 + pathSectors * 2;
    svd.type_m_path_table = _byteswap_ulong(svd.type_l_path_table + jolietPathSectors);
    PutRootRecord(svd, nodes[0], true);

    uint8_t terminator[ISO_SECTOR_SIZE]{};
    terminator[0] = 255;
    std::memcpy(terminator + 1, "CD001", 5);
    terminator[6] = 1;
    if (!WriteAll(output, systemArea.data(), systemArea.size()) ||
        !WriteAll(output, &pvd, sizeof(pvd)) || !WriteAll(output, &svd, sizeof(svd)) ||
        !WriteAll(output, terminator, sizeof(terminator))) {
        return false;
    }

    auto paddedWrite = [&](const std::vector<uint8_t>& bytes, const char* label) {
        if (!WriteAll(output, bytes.data(), bytes.size())) return false;
        const size_t padding = static_cast<size_t>(SectorsFor(bytes.size())) * ISO_SECTOR_SIZE - bytes.size();
        if (padding != 0) {
            std::vector<uint8_t> zeros(padding, 0);
            if (!WriteAll(output, zeros.data(), zeros.size())) return false;
        }
        if (padding > ISO_SECTOR_SIZE) {
            std::cerr << "[-] Invalid padding while writing " << label << ".\n";
            return false;
        }
        return true;
    };
    if (!paddedWrite(littlePath, "little-endian path table") ||
        !paddedWrite(bigPath, "big-endian path table") ||
        !paddedWrite(jolietLittlePath, "Joliet little-endian path table") ||
        !paddedWrite(jolietBigPath, "Joliet big-endian path table")) return false;

    std::cout << "[+] Building ISO-9660 Level " << cfg.isoLevel << " image with "
              << nodes.size() - 1 << " entries.\n";
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        std::vector<uint8_t> directory;
        BuildDirectoryData(nodes, i, directory, false);
        if (!WriteAll(output, directory.data(), directory.size())) return false;
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].directory) continue;
        std::vector<uint8_t> directory;
        BuildDirectoryData(nodes, i, directory, true);
        if (!WriteAll(output, directory.data(), directory.size())) return false;
    }

    std::vector<uint8_t> buffer(IO_BUFFER_SIZE);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Node& node = nodes[i];
        if (node.directory || node.fileSize == 0) continue;
        Win32Handle input(CreateFileW(node.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        if (!input.isValid()) {
            std::cerr << "[-] Cannot open source file " << node.path.string() << ".\n";
            return ReportWin32("opening source file");
        }
        uint64_t remaining = node.fileSize;
        while (remaining != 0) {
            const DWORD chunk = static_cast<DWORD>((std::min)(remaining, static_cast<uint64_t>(buffer.size())));
            DWORD read = 0;
            if (!ReadFile(input, buffer.data(), chunk, &read, nullptr) || read != chunk) {
                std::cerr << "[-] Short read while reading " << node.path.string() << ".\n";
                SetLastError(ERROR_READ_FAULT);
                return ReportWin32("reading source file");
            }
            if (!WriteAll(output, buffer.data(), chunk)) return false;
            remaining -= chunk;
        }
        const size_t padding = static_cast<size_t>(SectorsFor(node.fileSize)) * ISO_SECTOR_SIZE -
            static_cast<size_t>(node.fileSize);
        if (padding != 0) {
            std::memset(buffer.data(), 0, padding);
            if (!WriteAll(output, buffer.data(), padding)) return false;
        }
        if (cfg.verbose) std::cout << "    [sector " << node.extent << "] " << node.path.string() << "\n";
    }

    if (!FlushFileBuffers(output)) return ReportWin32("flushing the output image");
    std::cout << "[+] ISO image complete: " << cursor << " sectors, "
              << static_cast<uint64_t>(cursor) * ISO_SECTOR_SIZE << " bytes.\n";
    return true;
}

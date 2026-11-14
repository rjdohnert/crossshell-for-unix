#include "kgdb_dump.hpp"

#include <array>
#include <limits>
#include <vector>

#pragma pack(push, 1)
struct Elf64Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t programHeaderOffset;
    uint64_t sectionHeaderOffset;
    uint32_t flags;
    uint16_t headerSize;
    uint16_t programHeaderSize;
    uint16_t programHeaderCount;
    uint16_t sectionHeaderSize;
    uint16_t sectionHeaderCount;
    uint16_t sectionNameIndex;
};

struct Elf64ProgramHeader {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t virtualAddress;
    uint64_t physicalAddress;
    uint64_t fileSize;
    uint64_t memorySize;
    uint64_t alignment;
};

struct ElfNoteHeader {
    uint32_t nameSize;
    uint32_t descriptionSize;
    uint32_t type;
};
#pragma pack(pop)

static_assert(sizeof(Elf64Header) == 64);
static_assert(sizeof(Elf64ProgramHeader) == 56);
static_assert(sizeof(ElfNoteHeader) == 12);

namespace {
bool ReadAt(std::istream& input, uint64_t fileSize, uint64_t offset, void* output, size_t size) {
    if (offset > fileSize || size > fileSize - offset ||
        offset > static_cast<uint64_t>((std::numeric_limits<std::streamoff>::max)())) return false;
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!input) return false;
    input.read(static_cast<char*>(output), static_cast<std::streamsize>(size));
    return input.gcount() == static_cast<std::streamsize>(size);
}

bool AddAligned(uint64_t& value, uint32_t size) {
    const uint64_t aligned = (static_cast<uint64_t>(size) + 3u) & ~uint64_t{3};
    if (value > (std::numeric_limits<uint64_t>::max)() - aligned) return false;
    value += aligned;
    return true;
}

bool ReadNotes(std::istream& input, uint64_t fileSize, const Elf64ProgramHeader& segment,
    size_t& noteCount) {
    if (segment.fileSize > 64 * 1024 * 1024 ||
        segment.offset > fileSize || segment.fileSize > fileSize - segment.offset) return false;
    const uint64_t end = segment.offset + segment.fileSize;
    uint64_t cursor = segment.offset;
    while (cursor < end) {
        if (end - cursor < sizeof(ElfNoteHeader) || noteCount >= 100000) return false;
        ElfNoteHeader note{};
        if (!ReadAt(input, fileSize, cursor, &note, sizeof(note))) return false;
        cursor += sizeof(note);
        if (!AddAligned(cursor, note.nameSize) || !AddAligned(cursor, note.descriptionSize) ||
            cursor > end) return false;
        ++noteCount;
    }
    return cursor == end;
}
}

bool ParseBsdVmcore(std::istream& input, BsdVmcoreInfo& info, std::string& error) {
    info = {};
    error.clear();
    input.clear();
    input.seekg(0, std::ios::end);
    const std::streamoff end = input.tellg();
    if (end < static_cast<std::streamoff>(sizeof(Elf64Header))) {
        error = "file is too small to contain an ELF64 header";
        return false;
    }
    const uint64_t fileSize = static_cast<uint64_t>(end);
    Elf64Header header{};
    if (!ReadAt(input, fileSize, 0, &header, sizeof(header))) {
        error = "could not read ELF header";
        return false;
    }
    if (header.ident[0] != 0x7f || header.ident[1] != 'E' || header.ident[2] != 'L' ||
        header.ident[3] != 'F' || header.ident[4] != 2 || header.ident[5] != 1 ||
        header.ident[6] != 1 || header.type != 4 || header.version != 1 ||
        header.headerSize != sizeof(Elf64Header) ||
        header.programHeaderSize != sizeof(Elf64ProgramHeader) ||
        header.programHeaderCount == 0 || header.programHeaderCount > 4096) {
        error = "unsupported or malformed ELF core header";
        return false;
    }
    if (header.machine == 62) info.architecture = "x86_64";
    else if (header.machine == 183) info.architecture = "AArch64";
    else {
        error = "unsupported ELF machine type";
        return false;
    }

    const uint64_t tableSize =
        static_cast<uint64_t>(header.programHeaderCount) * sizeof(Elf64ProgramHeader);
    if (header.programHeaderOffset > fileSize || tableSize > fileSize - header.programHeaderOffset) {
        error = "program-header table extends beyond the file";
        return false;
    }

    info.machine = header.machine;
    info.programHeaderCount = header.programHeaderCount;
    for (uint16_t i = 0; i < header.programHeaderCount; ++i) {
        Elf64ProgramHeader segment{};
        const uint64_t offset = header.programHeaderOffset +
            static_cast<uint64_t>(i) * sizeof(Elf64ProgramHeader);
        if (!ReadAt(input, fileSize, offset, &segment, sizeof(segment))) {
            error = "could not read ELF program header";
            info = {};
            return false;
        }
        if (segment.type == 1) {
            if (segment.fileSize > segment.memorySize || segment.offset > fileSize ||
                segment.fileSize > fileSize - segment.offset) {
                error = "invalid PT_LOAD segment bounds";
                info = {};
                return false;
            }
            ++info.loadSegmentCount;
        } else if (segment.type == 4) {
            ++info.noteSegmentCount;
            if (!ReadNotes(input, fileSize, segment, info.noteRecordCount)) {
                error = "invalid PT_NOTE segment";
                info = {};
                return false;
            }
        }
    }
    if (info.loadSegmentCount == 0) {
        error = "ELF core contains no loadable segments";
        info = {};
        return false;
    }
    return true;
}

#include "iso_format.hpp"
#include "iso_inspector.hpp"
#include "win32_handle.hpp"
#include "xorriso_config.hpp"

bool IsoInspector::Inspect(const XorrisoConfig& cfg) {
    Win32Handle image(CreateFileW(cfg.isoPath.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!image.isValid()) {
        std::cerr << "[-] Cannot open ISO image (Win32 error " << GetLastError() << ").\n";
        return false;
    }
    LARGE_INTEGER offset;
    offset.QuadPart = static_cast<LONGLONG>(ISO_PVD_OFFSET);
    if (!SetFilePointerEx(image, offset, nullptr, FILE_BEGIN)) {
        std::cerr << "[-] Cannot seek to ISO volume descriptor (Win32 error " << GetLastError() << ").\n";
        return false;
    }

    IsoPrimaryVolumeDescriptor pvd{};
    bool hasJoliet = false;
    for (unsigned sector = 0; sector < 64; ++sector) {
        LARGE_INTEGER descriptorOffset;
        descriptorOffset.QuadPart = static_cast<LONGLONG>(ISO_PVD_OFFSET) +
            static_cast<LONGLONG>(sector) * ISO_SECTOR_SIZE;
        if (!SetFilePointerEx(image, descriptorOffset, nullptr, FILE_BEGIN)) return false;
        IsoPrimaryVolumeDescriptor descriptor{};
        DWORD read = 0;
        if (!ReadFile(image, &descriptor, sizeof(descriptor), &read, nullptr) ||
            read != sizeof(descriptor)) break;
        if (descriptor.type == 255 && std::memcmp(descriptor.id, "CD001", 5) == 0) break;
        if (descriptor.type == 1 && !pvd.type && std::memcmp(descriptor.id, "CD001", 5) == 0) {
            pvd = descriptor;
        }
        if (descriptor.type == 2 && std::memcmp(descriptor.id, "CD001", 5) == 0 &&
            std::memcmp(descriptor.unused3, "%/E", 3) == 0) {
            hasJoliet = true;
        }
    }
    if (pvd.type != 1 || std::memcmp(pvd.id, "CD001", 5) != 0 || pvd.version != 1 ||
        !pvd.volume_space_size.valid() || !pvd.logical_block_size.valid() ||
        !pvd.path_table_size.valid() || pvd.logical_block_size.lsb != ISO_SECTOR_SIZE) {
        std::cerr << "[-] Input is not a valid ISO-9660 primary volume descriptor.\n";
        return false;
    }

    const std::string volume(pvd.volume_id, sizeof(pvd.volume_id));
    const std::string system(pvd.system_id, sizeof(pvd.system_id));
    std::cout << "\n================ ISO VOLUME DESCRIPTION ================\n";
    std::cout << " Standard                     : ISO-9660\n";
    std::cout << " Joliet Alternate Tree         : " << (hasJoliet ? "present" : "absent") << "\n";
    std::cout << " System Identifier            : " << system << "\n";
    std::cout << " Volume Identifier            : " << volume << "\n";
    std::cout << " Volume Space Size            : " << pvd.volume_space_size.lsb << " sectors\n";
    std::cout << " Image Size                   : "
              << static_cast<uint64_t>(pvd.volume_space_size.lsb) * ISO_SECTOR_SIZE << " bytes\n";
    std::cout << " Logical Block Size           : " << pvd.logical_block_size.lsb << " bytes\n";
    std::cout << " Path Table Size              : " << pvd.path_table_size.lsb << " bytes\n";
    std::cout << " File Structure Version       : " << static_cast<int>(pvd.file_structure_version) << "\n";
    std::cout << "========================================================\n\n";
    return true;
}

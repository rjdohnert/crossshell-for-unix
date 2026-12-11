#include "cpio_compiler.hpp"
#include <limits>

bool CpioCompiler::appendFile(std::ostream& out, const std::string& archivePath, const fs::path& sourceFile,
                              uint32_t mode, std::string& error) {
        error.clear();
        std::error_code ec;
        uintmax_t fileSize = fs::file_size(sourceFile, ec);
        if (ec) {
            error = "cannot determine payload size for " + sourceFile.string() + ": " + ec.message();
            return false;
        }
        if (fileSize > std::numeric_limits<uint32_t>::max()) {
            error = "CPIO newc payload exceeds the 32-bit file size limit: " + sourceFile.string();
            return false;
        }
        if (archivePath.size() >= std::numeric_limits<uint32_t>::max()) {
            error = "CPIO archive path exceeds the 32-bit name size limit";
            return false;
        }
        uint32_t filesize = static_cast<uint32_t>(fileSize);
        uint32_t namesize = static_cast<uint32_t>(archivePath.size() + 1);

        char hdr[111];
        int headerSize = snprintf(hdr, sizeof(hdr),
                                  "070701%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x",
                                  1, mode, 0, 0, 1, static_cast<uint32_t>(time(nullptr)), filesize,
                                  0, 0, 0, 0, namesize, 0);
        if (headerSize != 110) {
            error = "failed to format CPIO newc header";
            return false;
        }

        out.write(hdr, 110);
        if (!out) { error = "failed writing CPIO newc header"; return false; }
        out.write(archivePath.c_str(), namesize);
        if (!out) { error = "failed writing CPIO archive path"; return false; }
        size_t padName = (4 - ((110 + namesize) % 4)) % 4;
        for (size_t i = 0; i < padName; ++i) out.put('\0');
        if (!out) { error = "failed padding CPIO archive path"; return false; }

        std::ifstream in(sourceFile, std::ios::binary);
        if (!in.is_open()) {
            error = "cannot open payload file: " + sourceFile.string();
            return false;
        }
        char buf[65536];
        uint64_t bytesWritten = 0;
        while (in.read(buf, sizeof(buf)) || in.gcount() > 0) {
            std::streamsize bytes = in.gcount();
            out.write(buf, bytes);
            if (!out) { error = "failed writing CPIO payload: " + sourceFile.string(); return false; }
            bytesWritten += static_cast<uint64_t>(bytes);
        }
        if (in.bad() || bytesWritten != fileSize) {
            error = "failed reading complete payload file: " + sourceFile.string();
            return false;
        }

        size_t padData = (4 - (filesize % 4)) % 4;
        for (size_t i = 0; i < padData; ++i) out.put('\0');
        if (!out) { error = "failed padding CPIO payload"; return false; }
        return true;
    }

bool CpioCompiler::appendTrailer(std::ostream& out, std::string& error) {
        error.clear();
        char hdr[111];
        std::string t = "TRAILER!!!";
        uint32_t namesize = (uint32_t)t.size() + 1;
        int headerSize = snprintf(hdr, sizeof(hdr),
                                  "070701%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x",
                                  0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, namesize, 0);
        if (headerSize != 110) { error = "failed to format CPIO trailer header"; return false; }
        out.write(hdr, 110);
        if (!out) { error = "failed writing CPIO trailer header"; return false; }
        out.write(t.c_str(), namesize);
        if (!out) { error = "failed writing CPIO trailer name"; return false; }
        size_t padName = (4 - ((110 + namesize) % 4)) % 4;
        for (size_t i = 0; i < padName; ++i) out.put('\0');
        if (!out) { error = "failed padding CPIO trailer"; return false; }
        return true;
    }

#include "cng_crypto.hpp"
#include "cpio_compiler.hpp"
#include "atomic_package_writer.hpp"
#include "header_serializer.hpp"
#include "help_formatter.hpp"
#include "rpm_format.hpp"
#include "rpmbuild_app.hpp"
#include "spec_parser.hpp"
#include "stage_runner.hpp"
#include <limits>

static bool wildcardMatch(const char* pat, const char* str) {
    while (*pat) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            if (!*pat) return true;
            while (*str) {
                if (wildcardMatch(pat, str)) return true;
                str++;
            }
            return false;
        } else if (*pat == '?') {
            if (!*str) return false;
            pat++;
            str++;
        } else {
            if (tolower(static_cast<unsigned char>(*pat)) != tolower(static_cast<unsigned char>(*str))) {
                return false;
            }
            pat++;
            str++;
        }
    }
    return *str == '\0';
}

static std::string normalizeMatchPath(const std::string& p) {
    std::string s = p;
    if (s.size() >= 2 && isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':') {
        s = s.substr(2);
    }
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    while (!s.empty() && s.front() == '/') {
        s.erase(0, 1);
    }
    return s;
}

static bool matchesFileSpec(const FileSpec& fileSpec, const std::string& relPath, bool isDirectory) {
    std::string pattern = normalizeMatchPath(fileSpec.path);
    if (fileSpec.directory) {
        if (!isDirectory) return false;
        if (wildcardMatch(pattern.c_str(), relPath.c_str())) return true;
        return pattern.find('/') == std::string::npos &&
               wildcardMatch(pattern.c_str(), fs::path(relPath).filename().string().c_str());
    }
    if (isDirectory) return false;
    if (wildcardMatch(pattern.c_str(), relPath.c_str())) return true;
    if (pattern.find('/') == std::string::npos &&
        wildcardMatch(pattern.c_str(), fs::path(relPath).filename().string().c_str())) return true;
    return relPath.rfind(pattern + "/", 0) == 0;
}

static bool writeSourceRpm(const std::string& srcOut, const SpecParser& spec, const std::string& specFilePath) {
    AtomicPackageWriter package;
    std::string error;
    if (!package.open(fs::path(srcOut), error)) {
        std::cerr << "error: " << error << "\n";
        return false;
    }
    std::ostream& srcRpm = package.output();

    RpmLeadRaw srcLead{};
    srcLead.magic = swap32(RPM_MAGIC_LEAD);
    srcLead.major = 3;
    srcLead.minor = 0;
    srcLead.type = swap16(1); // 1 = Source RPM
    srcLead.archnum = swap16(1);
    std::string leadPkgName = spec.name + "-" + spec.version + "-" + spec.release;
    strncpy_s(srcLead.name, sizeof(srcLead.name), leadPkgName.c_str(), _TRUNCATE);
    srcLead.osnum = swap16(1);
    srcLead.signature_type = swap16(5);
    srcRpm.write(reinterpret_cast<char*>(&srcLead), sizeof(srcLead));
    if (!srcRpm) {
        std::cerr << "error: Failed writing source package lead.\n";
        return false;
    }

    HeaderSerializer srcMainHdr;
    srcMainHdr.addString(RPMTAG_NAME, spec.name);
    srcMainHdr.addString(RPMTAG_VERSION, spec.version);
    srcMainHdr.addString(RPMTAG_RELEASE, spec.release);
    srcMainHdr.addString(RPMTAG_SUMMARY, spec.summary);
    srcMainHdr.addString(RPMTAG_DESCRIPTION, spec.description);
    srcMainHdr.addString(RPMTAG_OS, "windows");
    srcMainHdr.addString(RPMTAG_ARCH, "src");
    srcMainHdr.addString(RPMTAG_PAYLOADFORMAT, "cpio");
    srcMainHdr.addString(RPMTAG_PAYLOADCOMPRESSOR, "none");
    srcMainHdr.addInt32(RPMTAG_BUILDTIME, (uint32_t)time(nullptr));

    std::vector<char> serSrcMain = srcMainHdr.serialize();
    std::string srcSha256;
    if (!CngCrypto::calculateMemorySha256(serSrcMain.data(), serSrcMain.size(), srcSha256, error)) {
        std::cerr << "error: Cannot calculate source header SHA-256: " << error << "\n";
        return false;
    }

    HeaderSerializer srcSigHdr;
    srcSigHdr.addString(RPMTAG_SHA256HEADER, srcSha256);
    srcSigHdr.addInt32(RPMTAG_SIZE, (uint32_t)serSrcMain.size());
    std::vector<char> serSrcSig = srcSigHdr.serialize();

    srcRpm.write(serSrcSig.data(), serSrcSig.size());
    if (!srcRpm) {
        std::cerr << "error: Failed writing source package signature header.\n";
        return false;
    }
    std::streampos srcPos = srcRpm.tellp();
    if (srcPos == std::streampos(-1)) {
        std::cerr << "error: Failed locating source package header boundary.\n";
        return false;
    }
    std::streamoff srcPosition = static_cast<std::streamoff>(srcPos);
    if (srcPosition % 8 != 0) {
        size_t pad = static_cast<size_t>(8 - (srcPosition % 8));
        for (size_t i = 0; i < pad; ++i) srcRpm.put('\0');
    }
    srcRpm.write(serSrcMain.data(), serSrcMain.size());
    if (!srcRpm) {
        std::cerr << "error: Failed writing source package main header.\n";
        return false;
    }

    fs::path sPath(specFilePath);
    if (!CpioCompiler::appendFile(srcRpm, "./" + sPath.filename().generic_string(), sPath, 0100644, error)) {
        std::cerr << "error: " << error << "\n";
        return false;
    }

    fs::path specDir = fs::absolute(sPath).parent_path();
    std::vector<std::string> allSources = spec.sources;
    allSources.insert(allSources.end(), spec.patches.begin(), spec.patches.end());

    for (const auto& item : allSources) {
        fs::path itemPath(item);
        std::string fname = itemPath.filename().generic_string();
        fs::path candidate;
        std::error_code ec;
        if (fs::exists(itemPath, ec)) candidate = itemPath;
        else if (fs::exists(specDir / fname, ec)) candidate = specDir / fname;
        else if (fs::exists(fs::current_path() / "SOURCES" / fname, ec)) candidate = fs::current_path() / "SOURCES" / fname;
        else if (fs::exists(fs::current_path() / fname, ec)) candidate = fs::current_path() / fname;

        if (!candidate.empty()) {
            if (!CpioCompiler::appendFile(srcRpm, "./" + fname, candidate, 0100644, error)) {
                std::cerr << "error: " << error << "\n";
                return false;
            }
        }
    }

    if (!CpioCompiler::appendTrailer(srcRpm, error)) {
        std::cerr << "error: " << error << "\n";
        return false;
    }
    if (!package.publish(error)) {
        std::cerr << "error: " << error << "\n";
        return false;
    }
    std::error_code sizeError;
    auto outputSize = fs::file_size(srcOut, sizeError);
    if (sizeError) {
        std::cerr << "error: Cannot inspect completed source package: " << sizeError.message() << "\n";
        return false;
    }
    std::cout << "Wrote: " << fs::absolute(srcOut).string() << " (" << outputSize << " bytes)\n";
    return true;
}

int runRpmbuild(int argc, char* argv[]) {
    if (argc <= 1) {
        std::cerr << "rpmbuild: no spec file or build mode specified.\nTry 'rpmbuild --help' for more information.\n";
        return 1;
    }

    std::string specFilePath;
    std::string explicitOutput;
    std::string overrideBuildRoot;
    std::string overrideTarget;
    std::map<std::string, std::string> cliMacros;
    bool modeAll = false, modeBinary = false, modeSource = false, modePrep = false, modeCompile = false, modeInstall = false, modeCheckFiles = false;
    bool optClean = false, optVerbose = false;

    auto parseDefine = [&](const std::string& def) {
        std::string d = def;
        while (!d.empty() && (d.front() == ' ' || d.front() == '\t')) d.erase(0, 1);
        auto sp = d.find_first_of(" \t=");
        if (sp != std::string::npos) {
            std::string name = d.substr(0, sp);
            std::string val = d.substr(sp + 1);
            while (!val.empty() && (val.front() == ' ' || val.front() == '\t' || val.front() == '=')) val.erase(0, 1);
            cliMacros[name] = SpecParser::stripQuotes(val);
        } else if (!d.empty()) {
            cliMacros[d] = "1";
        }
    };

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-?") {
            printHelp();
            return 0;
        } else if (arg == "--version") {
            std::cout << "RPM build version 3.8.19\n";
            return 0;
        } else if (arg == "-ba") { modeAll = true; }
        else if (arg == "-bb") { modeBinary = true; }
        else if (arg == "-bs") { modeSource = true; }
        else if (arg == "-bp") { modePrep = true; }
        else if (arg == "-bc") { modeCompile = true; }
        else if (arg == "-bi") { modeInstall = true; }
        else if (arg == "-bl") { modeCheckFiles = true; }
        else if (arg == "--clean") { optClean = true; }
        else if (arg == "-v" || arg == "--verbose") { optVerbose = true; }
        else if (arg.rfind("--output=", 0) == 0) { explicitOutput = arg.substr(9); }
        else if ((arg == "--output" || arg == "-o") && i + 1 < argc) { explicitOutput = argv[++i]; }
        else if (arg.rfind("-o=", 0) == 0) { explicitOutput = arg.substr(3); }
        else if (arg.rfind("--buildroot=", 0) == 0) { overrideBuildRoot = arg.substr(12); }
        else if (arg == "--buildroot" && i + 1 < argc) { overrideBuildRoot = argv[++i]; }
        else if (arg.rfind("--target=", 0) == 0) { overrideTarget = arg.substr(9); }
        else if (arg == "--target" && i + 1 < argc) { overrideTarget = argv[++i]; }
        else if (arg.rfind("--define=", 0) == 0) { parseDefine(arg.substr(9)); }
        else if (arg == "--define" && i + 1 < argc) { parseDefine(argv[++i]); }
        else if (arg == "-D" && i + 1 < argc) { parseDefine(argv[++i]); }
        else if (arg.rfind("-D", 0) == 0 && arg.size() > 2) { parseDefine(arg.substr(2)); }
        else if (arg.rfind("-", 0) != 0) {
            specFilePath = arg;
        }
    }

    if (specFilePath.empty()) {
        std::cerr << "error: No spec file provided.\n";
        return 1;
    }

    if (!modeAll && !modeBinary && !modeSource && !modePrep && !modeCompile && !modeInstall && !modeCheckFiles) {
        modeBinary = true; // Default to binary package build
    }

    SpecParser spec;
    for (const auto& [k, v] : cliMacros) {
        spec.macros[k] = v;
        spec.cliDefinedMacros.insert(k);
        if (k == "name") spec.name = v;
        else if (k == "version") spec.version = v;
        else if (k == "release") spec.release = v;
    }

    if (!spec.parseFile(specFilePath)) return 1;
    if (!overrideBuildRoot.empty()) spec.buildRoot = overrideBuildRoot;
    if (!overrideTarget.empty()) spec.buildArch = overrideTarget;

    std::cout << "Executing build for package: " << spec.name << "-" << spec.version << "-" << spec.release << "\n";

    // Handle Source RPM only build (-bs)
    if (modeSource) {
        std::string srcOut = spec.name + "-" + spec.version + "-" + spec.release + ".src.rpm";
        return writeSourceRpm(srcOut, spec, specFilePath) ? 0 : 1;
    }

    if (!modeCheckFiles) {
        // 1. %prep Stage
        if (!StageRunner::execute(spec.prepScript, "prep", spec.buildRoot)) return 1;
        if (modePrep) return 0;

        // 2. %build Stage
        if (!StageRunner::execute(spec.buildScript, "build", spec.buildRoot)) return 1;
        if (modeCompile) return 0;

        // 3. %install Stage
        if (!StageRunner::execute(spec.installScript, "install", spec.buildRoot)) return 1;
        if (modeInstall) return 0;
    }

    // 4. File Discovery & SHA-256 Digest Matrix Generation
    if (modeCheckFiles) std::cout << "Checking %files entries in BUILDROOT...\n";
    else std::cout << "Processing %files section and calculating cryptographic SHA-256 digests...\n";
    std::vector<std::string> dirNames = {"/"};
    std::vector<std::string> baseNames;
    std::vector<uint32_t> dirIndexes;
    std::vector<uint32_t> fileSizes;
    std::vector<uint16_t> fileModes;
    std::vector<uint32_t> fileFlags;
    std::vector<std::string> fileDigests;

    struct DiscoveredFile {
        std::string relPath;
        fs::path fullDiskPath;
        uint32_t size;
        uint32_t mode;
        uint32_t flags;
        std::string sha256;
    };
    std::vector<DiscoveredFile> packageFiles;
    std::vector<bool> specFileMatched(spec.files.size(), false);

    fs::path bRoot(spec.buildRoot);
    std::error_code ec;
    fs::file_status rootStatus = fs::status(bRoot, ec);
    if (ec || !fs::exists(rootStatus) || !fs::is_directory(rootStatus)) {
        std::cerr << "error: BUILDROOT is not an accessible directory: " << spec.buildRoot;
        if (ec) std::cerr << " (" << ec.message() << ")";
        std::cerr << "\n";
        return 1;
    }

    if (spec.files.empty()) {
        std::cerr << "error: %files section contains no file entries.\n";
        return 1;
    }

    fs::recursive_directory_iterator entry(bRoot, fs::directory_options::none, ec);
    fs::recursive_directory_iterator end;
    if (ec) {
        std::cerr << "error: Cannot enumerate BUILDROOT: " << ec.message() << "\n";
        return 1;
    }
    while (entry != end) {
        const fs::directory_entry current = *entry;
        fs::file_status entryStatus = current.status(ec);
        if (ec) {
            std::cerr << "error: Cannot inspect BUILDROOT entry " << current.path().string()
                      << ": " << ec.message() << "\n";
            return 1;
        }
        bool isRegularFile = fs::is_regular_file(entryStatus);
        bool isDirectory = fs::is_directory(entryStatus);
        fs::path rel = current.path().lexically_relative(bRoot);
        if (rel.empty()) {
            std::cerr << "error: Cannot determine path relative to BUILDROOT for "
                      << current.path().string() << "\n";
            return 1;
        }
        std::string relStr = normalizeMatchPath(rel.generic_string());
        std::string fname = rel.filename().generic_string();
        bool matchedFile = false;
        bool fileModeSpecified = false;
        uint32_t mode = 0100644;
        uint32_t flags = 0;

        for (size_t fi = 0; fi < spec.files.size(); ++fi) {
            if (matchesFileSpec(spec.files[fi], relStr, isDirectory)) {
                specFileMatched[fi] = true;
                if (isRegularFile && !matchedFile) {
                    mode = spec.files[fi].mode;
                    flags = spec.files[fi].flags;
                    fileModeSpecified = spec.files[fi].modeSpecified;
                    matchedFile = true;
                }
            }
        }

        if (isRegularFile && matchedFile) {
            uintmax_t fileSize = current.file_size(ec);
            if (ec) {
                std::cerr << "error: Cannot determine file size for " << current.path().string()
                          << ": " << ec.message() << "\n";
                return 1;
            }
            if (fileSize > std::numeric_limits<uint32_t>::max()) {
                std::cerr << "error: File exceeds the 32-bit CPIO/RPM size limit: "
                          << current.path().string() << "\n";
                return 1;
            }
            uint32_t sz = static_cast<uint32_t>(fileSize);

            std::string ext = rel.extension().string();
            for (char& c : ext) c = (char)tolower(static_cast<unsigned char>(c));
            if (!fileModeSpecified && mode == 0100644 &&
                (ext == ".exe" || ext == ".bat" || ext == ".cmd" || ext == ".ps1")) {
                mode = 0100755;
            }

            std::string hash;
            if (!modeCheckFiles) {
                std::string hashError;
                if (!CngCrypto::calculateFileSha256(current.path(), hash, hashError)) {
                    std::cerr << "error: Cannot calculate SHA-256 for " << current.path().string()
                              << ": " << hashError << "\n";
                    return 1;
                }
            }
            if (!modeCheckFiles) {
                std::string dir = rel.parent_path().generic_string();
                if (!dir.empty()) dir = "/" + normalizeMatchPath(dir) + "/";
                else dir = "/";

                auto it = std::find(dirNames.begin(), dirNames.end(), dir);
                uint32_t dIdx = 0;
                if (it == dirNames.end()) {
                    dIdx = (uint32_t)dirNames.size();
                    dirNames.push_back(dir);
                } else {
                    dIdx = (uint32_t)(it - dirNames.begin());
                }

                dirIndexes.push_back(dIdx);
                baseNames.push_back(fname);
                fileSizes.push_back(sz);
                fileModes.push_back((uint16_t)mode);
                fileFlags.push_back(flags);
                fileDigests.push_back(hash);
                packageFiles.push_back({relStr, current.path(), sz, mode, flags, hash});
                if (optVerbose) {
                    std::cout << "  File: " << relStr << " [SHA256: " << hash.substr(0, 12)
                              << "... Mode: 0" << std::oct << mode << std::dec << "]\n";
                }
            }
        }
        entry.increment(ec);
        if (ec) {
            std::cerr << "error: Failed while enumerating BUILDROOT: " << ec.message() << "\n";
            return 1;
        }
    }

    if (modeCheckFiles) {
        bool missingFiles = false;
        for (size_t fi = 0; fi < spec.files.size(); ++fi) {
            if (!specFileMatched[fi]) {
                std::cerr << "error: File not found: " << spec.files[fi].path << "\n";
                missingFiles = true;
            }
        }
        if (missingFiles) return 1;
        std::cout << "Check %files passed cleanly. Total entries: " << spec.files.size() << "\n";
        return 0;
    }
    if (packageFiles.empty()) {
        std::cerr << "error: No files staged in BUILDROOT matching %files entries.\n";
        return 1;
    }

    // 5. Serialize Immutable Main Header
    HeaderSerializer mainHdr;
    mainHdr.addString(RPMTAG_NAME, spec.name);
    mainHdr.addString(RPMTAG_VERSION, spec.version);
    mainHdr.addString(RPMTAG_RELEASE, spec.release);
    
    uint32_t epVal = 0;
    try {
        unsigned long parsedEpoch = std::stoul(spec.epoch);
        if (parsedEpoch > std::numeric_limits<uint32_t>::max()) {
            std::cerr << "error: Epoch exceeds the RPM 32-bit limit.\n";
            return 1;
        }
        epVal = static_cast<uint32_t>(parsedEpoch);
    } catch (...) {
        std::cerr << "error: Invalid Epoch value: " << spec.epoch << "\n";
        return 1;
    }
    mainHdr.addInt32(RPMTAG_EPOCH, epVal);

    mainHdr.addString(RPMTAG_SUMMARY, spec.summary);
    mainHdr.addString(RPMTAG_DESCRIPTION, spec.description);
    mainHdr.addString(RPMTAG_VENDOR, spec.vendor);
    mainHdr.addString(RPMTAG_PACKAGER, spec.packager);
    mainHdr.addString(RPMTAG_LICENSE, spec.license);
    mainHdr.addString(RPMTAG_GROUP, spec.group);
    mainHdr.addString(RPMTAG_URL, spec.url);
    mainHdr.addString(RPMTAG_OS, "windows");
    mainHdr.addString(RPMTAG_ARCH, spec.buildArch);
    mainHdr.addString(RPMTAG_PAYLOADFORMAT, "cpio");
    mainHdr.addString(RPMTAG_PAYLOADCOMPRESSOR, "none");
    mainHdr.addInt32(RPMTAG_BUILDTIME, (uint32_t)time(nullptr));

    uint64_t totalSize = 0;
    for (uint32_t sz : fileSizes) totalSize += sz;
    if (totalSize > std::numeric_limits<uint32_t>::max()) {
        std::cerr << "error: Total installed file size exceeds the RPM 32-bit limit.\n";
        return 1;
    }
    uint32_t totalInstalledSize = static_cast<uint32_t>(totalSize);
    mainHdr.addInt32(RPMTAG_SIZE, totalInstalledSize);

    if (!spec.preScript.empty()) mainHdr.addString(RPMTAG_PREIN, spec.preScript);
    if (!spec.postScript.empty()) mainHdr.addString(RPMTAG_POSTIN, spec.postScript);
    if (!spec.preunScript.empty()) mainHdr.addString(RPMTAG_PREUN, spec.preunScript);
    if (!spec.postunScript.empty()) mainHdr.addString(RPMTAG_POSTUN, spec.postunScript);

    // Modern Indexed Path Triples & Digest Matrix
    mainHdr.addStringArray(RPMTAG_DIRNAMES, dirNames);
    mainHdr.addStringArray(RPMTAG_BASENAMES, baseNames);
    mainHdr.addUint32Array(RPMTAG_DIRINDEXES, dirIndexes);
    mainHdr.addUint32Array(RPMTAG_FILESIZES, fileSizes);
    mainHdr.addUint16Array(RPMTAG_FILEMODES, fileModes);
    mainHdr.addUint32Array(RPMTAG_FILEFLAGS, fileFlags);
    mainHdr.addStringArray(RPMTAG_FILEDIGESTS, fileDigests);

    // Dependencies
    if (!spec.requirements.empty()) {
        std::vector<std::string> reqN, reqV;
        std::vector<uint32_t> reqF;
        for (const auto& r : spec.requirements) {
            reqN.push_back(r.name);
            reqV.push_back(r.version);
            reqF.push_back(r.flags);
        }
        mainHdr.addStringArray(RPMTAG_REQUIRENAME, reqN);
        mainHdr.addStringArray(RPMTAG_REQUIREVERSION, reqV);
        mainHdr.addUint32Array(RPMTAG_REQUIREFLAGS, reqF);
    }

    if (!spec.provides.empty()) {
        std::vector<std::string> provN, provV;
        std::vector<uint32_t> provF;
        for (const auto& p : spec.provides) {
            provN.push_back(p.name);
            provV.push_back(p.version);
            provF.push_back(p.flags);
        }
        mainHdr.addStringArray(RPMTAG_PROVIDENAME, provN);
        mainHdr.addStringArray(RPMTAG_PROVIDEVERSION, provV);
        mainHdr.addUint32Array(RPMTAG_PROVIDEFLAGS, provF);
    }

    if (!spec.conflicts.empty()) {
        std::vector<std::string> confN;
        std::vector<std::string> confV;
        std::vector<uint32_t> confF;
        for (const auto& c : spec.conflicts) {
            confN.push_back(c.name);
            confV.push_back(c.version);
            confF.push_back(c.flags);
        }
        mainHdr.addStringArray(RPMTAG_CONFLICTNAME, confN);
        mainHdr.addStringArray(RPMTAG_CONFLICTVERSION, confV);
        mainHdr.addUint32Array(RPMTAG_CONFLICTFLAGS, confF);
    }

    std::vector<char> serializedMainHdr = mainHdr.serialize();

    // 6. Calculate Immutable Header SHA-256 Digest
    std::string headerSha256;
    std::string cryptoError;
    if (!CngCrypto::calculateMemorySha256(serializedMainHdr.data(), serializedMainHdr.size(),
                                          headerSha256, cryptoError)) {
        std::cerr << "error: Cannot calculate package header SHA-256: " << cryptoError << "\n";
        return 1;
    }

    // 7. Serialize Signature Header
    HeaderSerializer sigHdr;
    sigHdr.addString(RPMTAG_SHA256HEADER, headerSha256);
    sigHdr.addInt32(RPMTAG_SIZE, (uint32_t)serializedMainHdr.size());
    std::vector<char> serializedSigHdr = sigHdr.serialize();

    // 8. Determine Output Path
    std::string finalOut = explicitOutput;
    if (finalOut.empty()) {
        finalOut = spec.name + "-" + spec.version + "-" + spec.release + "." + spec.buildArch + ".rpm";
    }

    // 9. Write Binary RPM File (Lead + Sig Header + 8-byte Align + Main Header + CPIO Payload)
    AtomicPackageWriter package;
    if (!package.open(fs::path(finalOut), cryptoError)) {
        std::cerr << "error: " << cryptoError << "\n";
        return 1;
    }
    std::ostream& rpm = package.output();

    RpmLeadRaw lead{};
    lead.magic = swap32(RPM_MAGIC_LEAD);
    lead.major = 3;
    lead.minor = 0;
    lead.type = 0;
    lead.archnum = swap16(1);
    std::string leadPkgName = spec.name + "-" + spec.version + "-" + spec.release;
    strncpy_s(lead.name, sizeof(lead.name), leadPkgName.c_str(), _TRUNCATE);
    lead.osnum = swap16(1);
    lead.signature_type = swap16(5);
    rpm.write(reinterpret_cast<char*>(&lead), sizeof(lead));
    if (!rpm) {
        std::cerr << "error: Failed writing package lead.\n";
        return 1;
    }

    rpm.write(serializedSigHdr.data(), serializedSigHdr.size());
    if (!rpm) {
        std::cerr << "error: Failed writing package signature header.\n";
        return 1;
    }

    std::streampos pos = rpm.tellp();
    if (pos == std::streampos(-1)) {
        std::cerr << "error: Failed locating package header boundary.\n";
        return 1;
    }
    std::streamoff position = static_cast<std::streamoff>(pos);
    if (position % 8 != 0) {
        size_t pad = static_cast<size_t>(8 - (position % 8));
        for (size_t i = 0; i < pad; ++i) rpm.put('\0');
    }
    if (!rpm) {
        std::cerr << "error: Failed aligning package headers.\n";
        return 1;
    }

    rpm.write(serializedMainHdr.data(), serializedMainHdr.size());
    if (!rpm) {
        std::cerr << "error: Failed writing package main header.\n";
        return 1;
    }

    for (const auto& pf : packageFiles) {
        std::string cpioPath = pf.relPath;
        while (!cpioPath.empty() && (cpioPath[0] == '/' || cpioPath[0] == '\\')) cpioPath = cpioPath.substr(1);
        if (!CpioCompiler::appendFile(rpm, "./" + cpioPath, pf.fullDiskPath, pf.mode, cryptoError)) {
            std::cerr << "error: " << cryptoError << "\n";
            return 1;
        }
    }
    if (!CpioCompiler::appendTrailer(rpm, cryptoError)) {
        std::cerr << "error: " << cryptoError << "\n";
        return 1;
    }

    if (!package.publish(cryptoError)) {
        std::cerr << "error: " << cryptoError << "\n";
        return 1;
    }
    std::error_code outputSizeError;
    auto outputSize = fs::file_size(finalOut, outputSizeError);
    if (outputSizeError) {
        std::cerr << "error: Cannot inspect completed package: " << outputSizeError.message() << "\n";
        return 1;
    }
    std::cout << "Wrote: " << fs::absolute(finalOut).string() << " (" << outputSize << " bytes)\n";

    // If -ba was specified, also generate source package (.src.rpm)
    if (modeAll) {
        std::string srcOut = spec.name + "-" + spec.version + "-" + spec.release + ".src.rpm";
        if (!writeSourceRpm(srcOut, spec, specFilePath)) return 1;
    }

    if (!spec.cleanScript.empty()) {
        StageRunner::execute(spec.cleanScript, "clean", spec.buildRoot);
    }

    if (optClean) {
        fs::remove_all(bRoot, ec);
    }
    return 0;
}

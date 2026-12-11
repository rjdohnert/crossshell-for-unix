#include "dependency_spec.hpp"
#include "file_spec.hpp"
#include "rpm_format.hpp"
#include "spec_parser.hpp"
#include <stdexcept>

SpecParser::SpecParser() {
        // Built-in standard directory macros adapted for Windows
        macros["_prefix"]        = "C:\\Program Files";
        macros["_bindir"]        = "C:\\Program Files\\%{name}\\bin";
        macros["_sysconfdir"]    = "C:\\ProgramData\\%{name}\\config";
        macros["_datadir"]       = "C:\\Program Files\\%{name}\\share";
        macros["_defaultdocdir"] = "C:\\Program Files\\%{name}\\doc";
        macros["_tmppath"]       = fs::temp_directory_path().string();
    }

std::string SpecParser::stripQuotes(const std::string& str) {
        std::string s = str;
        size_t first = s.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        size_t last = s.find_last_not_of(" \t\r\n");
        s = s.substr(first, (last - first + 1));
        if (s.size() >= 2) {
            if ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')) {
                s = s.substr(1, s.size() - 2);
            }
        }
        return s;
    }

std::string SpecParser::expandBracedOnly(const std::string& input) {
        std::string result = input;
        int depth = 0;
        while (depth++ < 15) {
            bool matched = false;
            std::regex bracedRegex(R"(%\{([a-zA-Z0-9_]+)\})");
            std::smatch match;
            if (std::regex_search(result, match, bracedRegex)) {
                std::string key = match[1].str();
                std::string val = getMacroValue(key);
                result = result.substr(0, match.position(0)) + val + result.substr(match.position(0) + match.length(0));
                matched = true;
            }
            if (!matched) break;
        }
        return result;
    }

std::string SpecParser::expand(const std::string& input) {
        std::string result = input;
        int depth = 0;

        while (depth++ < 15) {
            bool matched = false;

            // 1. Match %{macro_name}
            std::regex bracedRegex(R"(%\{([a-zA-Z0-9_]+)\})");
            std::smatch match;
            if (std::regex_search(result, match, bracedRegex)) {
                std::string key = match[1].str();
                std::string val = getMacroValue(key);
                result = result.substr(0, match.position(0)) + val + result.substr(match.position(0) + match.length(0));
                matched = true;
            }

            // 2. Match %macro_name (without braces) - only if NOT part of Windows batch %VAR%
            if (!matched) {
                std::regex simpleRegex(R"(%([a-zA-Z0-9_]+))");
                if (std::regex_search(result, match, simpleRegex)) {
                    size_t afterMatch = match.position(0) + match.length(0);
                    if (afterMatch < result.size() && result[afterMatch] == '%') {
                        // Skip Windows environment variables like %BUILDROOT%
                    } else {
                        std::string key = match[1].str();
                        if (key != "prep" && key != "build" && key != "install" && key != "clean" &&
                            key != "pre" && key != "post" && key != "preun" && key != "postun" &&
                            key != "files" && key != "description" && key != "package" &&
                            key != "setup" && key != "autosetup" && key != "patch") {
                            std::string val = getMacroValue(key);
                            if (!val.empty() || macros.count(key) > 0) {
                                result = result.substr(0, match.position(0)) + val + result.substr(match.position(0) + match.length(0));
                                matched = true;
                            }
                        }
                    }
                }
            }

            if (!matched) break;
        }
        return result;
    }

std::string SpecParser::getMacroValue(const std::string& key) {
        std::string lowerKey = key;
        for (char& c : lowerKey) c = (char)tolower((unsigned char)c);

        if (lowerKey == "name") return !name.empty() ? name : (macros.count("name") ? macros["name"] : "");
        if (lowerKey == "version") return !version.empty() ? version : (macros.count("version") ? macros["version"] : "");
        if (lowerKey == "release") return !release.empty() ? release : (macros.count("release") ? macros["release"] : "");
        if (lowerKey == "epoch") return !epoch.empty() ? epoch : (macros.count("epoch") ? macros["epoch"] : "0");
        if (lowerKey == "buildroot" || lowerKey == "build_root") return !buildRoot.empty() ? buildRoot : (macros.count("buildroot") ? macros["buildroot"] : "");
        if (lowerKey == "_tmppath") return fs::temp_directory_path().string();

        auto it = macros.find(key);
        if (it != macros.end()) return it->second;
        auto itLower = macros.find(lowerKey);
        if (itLower != macros.end()) return itLower->second;

        return "";
    }

bool SpecParser::parseFile(const fs::path& specPath) {
        std::ifstream file(specPath);
        if (!file.is_open()) {
            std::cerr << "error: Cannot open spec file: " << specPath.string() << "\n";
            return false;
        }

        std::string line;
        std::string currentSection = "HEADER";
        std::stringstream sectionBuffer;
        std::set<std::string> requiredFields;
        size_t lineNumber = 0;

        auto flushSection = [&]() {
            std::string content = sectionBuffer.str();
            sectionBuffer.str("");
            sectionBuffer.clear();
            std::string expanded = expandBracedOnly(content);
            if (currentSection == "%prep") prepScript = expanded;
            else if (currentSection == "%build") buildScript = expanded;
            else if (currentSection == "%install") installScript = expanded;
            else if (currentSection == "%clean") cleanScript = expanded;
            else if (currentSection == "%pre") preScript = expanded;
            else if (currentSection == "%post") postScript = expanded;
            else if (currentSection == "%preun") preunScript = expanded;
            else if (currentSection == "%postun") postunScript = expanded;
            else if (currentSection == "%description") description = expanded;
        };

        bool firstLine = true;
        while (std::getline(file, line)) {
            ++lineNumber;
            if (firstLine) {
                firstLine = false;
                if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
                    line = line.substr(3);
                }
            }
            size_t first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) continue;
            size_t last = line.find_last_not_of(" \t\r\n");
            std::string trimmed = line.substr(first, (last - first + 1));

            if (trimmed.rfind("#", 0) == 0) continue; // Comments

            bool isDefine = trimmed == "%define" ||
                (trimmed.rfind("%define", 0) == 0 && isspace(static_cast<unsigned char>(trimmed[7])));
            bool isGlobal = trimmed == "%global" ||
                (trimmed.rfind("%global", 0) == 0 && isspace(static_cast<unsigned char>(trimmed[7])));
            if (isDefine || isGlobal) {
                if (currentSection != "HEADER") {
                    std::cerr << "error: " << specPath.string() << ":" << lineNumber
                              << ": macro definitions are only supported in the header.\n";
                    return false;
                }
                std::istringstream iss(trimmed);
                std::string directive, key, val;
                iss >> directive >> key;
                if (key.empty()) {
                    std::cerr << "error: " << specPath.string() << ":" << lineNumber
                              << ": macro definition requires a name.\n";
                    return false;
                }
                std::getline(iss, val);
                size_t vFirst = val.find_first_not_of(" \t");
                if (vFirst != std::string::npos) val = val.substr(vFirst);
                val = stripQuotes(val);
                bool isCliDefined = false;
                for (const auto& m : cliDefinedMacros) {
                    if (_stricmp(m.c_str(), key.c_str()) == 0) {
                        isCliDefined = true;
                        break;
                    }
                }
                if (!isCliDefined) {
                    macros[key] = val;
                    if (key == "name") name = val;
                    else if (key == "version") version = val;
                    else if (key == "release") release = val;
                }
                continue;
            }

            auto isSectionHeader = [](const std::string& token) {
                return token == "%prep" || token == "%build" || token == "%install" ||
                       token == "%clean" || token == "%pre" || token == "%post" ||
                       token == "%preun" || token == "%postun" || token == "%files" ||
                       token == "%description" || token == "%package" || token == "%changelog";
            };

            if (trimmed[0] == '%') {
                std::istringstream iss(trimmed);
                std::string firstWord;
                iss >> firstWord;
                if (isSectionHeader(firstWord)) {
                    if (firstWord == "%package" || firstWord == "%changelog") {
                        std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                  << ": unsupported directive " << firstWord << ".\n";
                        return false;
                    }
                    std::string extra;
                    if (iss >> extra) {
                        std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                  << ": section options are unsupported: " << firstWord << ".\n";
                        return false;
                    }
                    flushSection();
                    currentSection = firstWord;
                    continue;
                }
                if (firstWord.rfind("%{", 0) != 0 && firstWord.rfind("%%", 0) != 0) {
                    std::cerr << "error: " << specPath.string() << ":" << lineNumber
                              << ": unsupported directive " << firstWord << ".\n";
                    return false;
                }
            }

            if (currentSection == "HEADER") {
                auto sep = trimmed.find(':');
                if (sep == std::string::npos) {
                    std::cerr << "error: " << specPath.string() << ":" << lineNumber
                              << ": expected a supported metadata field.\n";
                    return false;
                }
                {
                    std::string key = trimmed.substr(0, sep);
                    key = stripQuotes(key);
                    if (key.empty()) {
                        std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                  << ": metadata field name is empty.\n";
                        return false;
                    }
                    std::string val = trimmed.substr(sep + 1);
                    size_t vFirst = val.find_first_not_of(" \t");
                    if (vFirst != std::string::npos) val = val.substr(vFirst);
                    val = expand(stripQuotes(val));

                    std::string lowerKey = key;
                    for (char& c : lowerKey) c = (char)tolower((unsigned char)c);

                    auto isCli = [&](const std::string& k) {
                        for (const auto& m : cliDefinedMacros) {
                            if (_stricmp(m.c_str(), k.c_str()) == 0) return true;
                        }
                        return false;
                    };

                    if (lowerKey == "name") { requiredFields.insert("name"); if (!isCli("name")) { name = val; macros["name"] = val; } }
                    else if (lowerKey == "version") { requiredFields.insert("version"); if (!isCli("version")) { version = val; macros["version"] = val; } }
                    else if (lowerKey == "release") { requiredFields.insert("release"); if (!isCli("release")) { release = val; macros["release"] = val; } }
                    else if (lowerKey == "epoch") { epoch = val; macros["epoch"] = val; }
                    else if (lowerKey == "summary") { requiredFields.insert("summary"); summary = val; }
                    else if (lowerKey == "license") { requiredFields.insert("license"); license = val; }
                    else if (lowerKey == "group") group = val;
                    else if (lowerKey == "url") url = val;
                    else if (lowerKey == "vendor") vendor = val;
                    else if (lowerKey == "packager") packager = val;
                    else if (lowerKey == "buildarch") buildArch = val;
                    else if (lowerKey == "buildroot") buildRoot = val;
                    else if (lowerKey == "source" || std::regex_match(lowerKey, std::regex(R"(source[0-9]+)"))) {
                        if (val.empty()) {
                            std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                      << ": source path must not be empty.\n";
                            return false;
                        }
                        sources.push_back(val);
                    }
                    else if (lowerKey == "patch" || std::regex_match(lowerKey, std::regex(R"(patch[0-9]+)"))) {
                        if (val.empty()) {
                            std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                      << ": patch path must not be empty.\n";
                            return false;
                        }
                        patches.push_back(val);
                    }
                    else if (lowerKey == "requires" || lowerKey == "provides" || lowerKey == "conflicts") {
                        std::string dependencyError;
                        std::vector<DependencySpec>* target = lowerKey == "requires" ? &requirements :
                            (lowerKey == "provides" ? &provides : &conflicts);
                        if (!parseDependencyList(val, *target, dependencyError)) {
                            std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                      << ": invalid " << key << ": " << dependencyError << "\n";
                            return false;
                        }
                    } else {
                        std::cerr << "error: " << specPath.string() << ":" << lineNumber
                                  << ": unsupported metadata field " << key << ".\n";
                        return false;
                    }
                }
            } else if (currentSection == "%files") {
                std::string fileError;
                if (!parseFileDirective(trimmed, fileError)) {
                    std::cerr << "error: " << specPath.string() << ":" << lineNumber
                              << ": invalid %files entry: " << fileError << "\n";
                    return false;
                }
            } else {
                sectionBuffer << line << "\n";
            }
        }
        if (file.bad()) {
            std::cerr << "error: Failed reading spec file: " << specPath.string() << "\n";
            return false;
        }
        flushSection();

        for (const auto& field : { "name", "version", "release", "summary", "license" }) {
            if (!requiredFields.count(field) ||
                (field == std::string("name") ? name.empty() :
                 field == std::string("version") ? version.empty() :
                 field == std::string("release") ? release.empty() :
                 field == std::string("summary") ? summary.empty() : license.empty())) {
                std::cerr << "error: " << specPath.string()
                          << ": required metadata field is missing or empty: " << field << ".\n";
                return false;
            }
        }
        if (description.empty()) {
            std::cerr << "error: " << specPath.string() << ": required %description section is missing or empty.\n";
            return false;
        }
        if (epoch.empty() || !std::regex_match(epoch, std::regex(R"([0-9]+)"))) {
            std::cerr << "error: " << specPath.string() << ": Epoch must be a non-negative integer.\n";
            return false;
        }
        if (buildArch.empty()) {
            std::cerr << "error: " << specPath.string() << ": BuildArch must not be empty.\n";
            return false;
        }

        if (buildRoot.empty()) {
            buildRoot = (fs::temp_directory_path() / ("BUILDROOT_" + name + "-" + version + "-" + release)).string();
        }
        buildRoot = expand(buildRoot);
        return true;
    }

bool SpecParser::parseDependencyList(const std::string& line, std::vector<DependencySpec>& list, std::string& error) {
        std::vector<DependencySpec> parsed;
        size_t start = 0;
        while (start <= line.size()) {
            size_t comma = line.find(',', start);
            std::string item = stripQuotes(line.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (item.empty()) {
                error = "empty dependency";
                return false;
            }

            std::smatch opMatch;
            std::regex opRegex(R"((>=|<=|==|=|>|<))");
            bool hasOperator = std::regex_search(item, opMatch, opRegex);
            DependencySpec dep;
            if (!hasOperator) {
                if (item.find_first_of(" \t\r\n") != std::string::npos ||
                    item.find_first_of("<>=") != std::string::npos) {
                    error = "dependency names may not contain whitespace or comparison operators: " + item;
                    return false;
                }
                dep.name = item;
                int depth = 0;
                for (char c : dep.name) {
                    if (c == '(') ++depth;
                    else if (c == ')' && --depth < 0) {
                        error = "unbalanced dependency name: " + item;
                        return false;
                    }
                }
                if (depth != 0) {
                    error = "unbalanced dependency name: " + item;
                    return false;
                }
            } else {
                size_t opPos = static_cast<size_t>(opMatch.position());
                std::string namePart = stripQuotes(item.substr(0, opPos));
                std::string rhs = stripQuotes(item.substr(opPos));
                bool parenthesized = !namePart.empty() && namePart.back() == '(';
                if (parenthesized) namePart = stripQuotes(namePart.substr(0, namePart.size() - 1));
                bool closesParenthesis = !rhs.empty() && rhs.back() == ')';
                if (closesParenthesis) rhs = stripQuotes(rhs.substr(0, rhs.size() - 1));
                if (parenthesized != closesParenthesis) {
                    error = "unbalanced version constraint: " + item;
                    return false;
                }
                dep.name = namePart;
                if (dep.name.empty() || dep.name.find_first_of(" \t\r\n<>=,") != std::string::npos) {
                    error = "invalid dependency name: " + dep.name;
                    return false;
                }
                std::smatch parsedRhs;
                if (!std::regex_match(rhs, parsedRhs, std::regex(R"((>=|<=|==|=|>|<)\s*([^\s(),<> =]+))"))) {
                    error = "comparison operator must have exactly one version: " + item;
                    return false;
                }
                std::string op = parsedRhs[1].str();
                dep.version = parsedRhs[2].str();
                if (op == ">=") dep.flags = RPMSENSE_GREATER | RPMSENSE_EQUAL;
                else if (op == "<=") dep.flags = RPMSENSE_LESS | RPMSENSE_EQUAL;
                else if (op == "=" || op == "==") dep.flags = RPMSENSE_EQUAL;
                else if (op == ">") dep.flags = RPMSENSE_GREATER;
                else dep.flags = RPMSENSE_LESS;
            }
            parsed.push_back(dep);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        list.insert(list.end(), parsed.begin(), parsed.end());
        return true;
    }

bool SpecParser::parseFileDirective(const std::string& line, std::string& error) {
        FileSpec spec;
        std::string pathPart = line;
        bool customModeSet = false;

        // Parse %attr(mode, user, group)
        if (pathPart.rfind("%attr(", 0) == 0) {
            auto closeParen = pathPart.find(')');
            if (closeParen == std::string::npos) {
                error = "unterminated %attr directive";
                return false;
            }
            std::string attrBody = pathPart.substr(6, closeParen - 6);
            pathPart = pathPart.substr(closeParen + 1);

            std::stringstream attrSS(attrBody);
            std::string modeStr;
            if (std::getline(attrSS, modeStr, ',')) {
                size_t mFirst = modeStr.find_first_not_of(" \t-");
                if (mFirst != std::string::npos) {
                    std::string modeText = modeStr.substr(mFirst);
                    try {
                        size_t consumed = 0;
                        uint32_t oct = static_cast<uint32_t>(std::stoul(modeText, &consumed, 8));
                        if (consumed != modeText.size() || oct == 0) throw std::invalid_argument("invalid mode");
                        spec.mode = (oct >= 0100000) ? oct : (0100000 | oct);
                        customModeSet = true;
                        spec.modeSpecified = true;
                    } catch (...) {
                        error = "invalid mode in %attr directive";
                        return false;
                    }
                }
            }
        }

        pathPart = stripQuotes(pathPart);
        auto consumeDirective = [&](const std::string& directive) {
            if (pathPart == directive ||
                (pathPart.size() > directive.size() && pathPart.compare(0, directive.size(), directive) == 0 &&
                 isspace(static_cast<unsigned char>(pathPart[directive.size()])))) {
                pathPart = stripQuotes(pathPart.substr(directive.size()));
                return true;
            }
            return false;
        };

        if (pathPart.rfind("%config(noreplace)", 0) == 0 &&
            (pathPart.size() == 18 || isspace(static_cast<unsigned char>(pathPart[18])))) {
            spec.flags |= (RPMFILE_CONFIG | RPMFILE_NOREPLACE);
            pathPart = stripQuotes(pathPart.substr(18));
        } else if (consumeDirective("%config")) {
            spec.flags |= RPMFILE_CONFIG;
        } else if (consumeDirective("%doc")) {
            spec.flags |= RPMFILE_DOC;
        } else if (consumeDirective("%dir")) {
            spec.directory = true;
        } else if (!pathPart.empty() && pathPart[0] == '%') {
            error = "unsupported file directive";
            return false;
        }

        pathPart = stripQuotes(pathPart);
        if (pathPart.empty()) {
            error = "file path is empty";
            return false;
        }
        spec.path = expand(pathPart);

        if (!customModeSet) {
            spec.mode = (spec.path.find(".exe") != std::string::npos ||
                         spec.path.find(".bat") != std::string::npos ||
                         spec.path.find(".cmd") != std::string::npos ||
                         spec.path.find(".ps1") != std::string::npos) ? 0100755 : 0100644;
        }
        files.push_back(spec);
        return true;
    }

#include "format.hpp"

#include "win_acl.hpp"

#include <iomanip>
#include <ostream>
#include <sstream>
#include <string_view>

namespace Getfacl {
namespace {

std::string Escape(std::wstring_view value) {
    std::string utf8;
    if (!ToUtf8(value, utf8)) {
        return "<invalid-utf16>";
    }

    static constexpr char hex[] = "0123456789ABCDEF";
    std::string escaped;
    for (unsigned char character : utf8) {
        if (character < 0x20 || character == 0x7f) {
            escaped += "\\x";
            escaped.push_back(hex[character >> 4]);
            escaped.push_back(hex[character & 0x0f]);
        } else if (character == '\\' || character == ':') {
            escaped.push_back('\\');
            escaped.push_back(static_cast<char>(character));
        } else {
            escaped.push_back(static_cast<char>(character));
        }
    }
    return escaped;
}

const char* KindName(AceKind kind) {
    switch (kind) {
        case AceKind::Allow: return "allow";
        case AceKind::Deny: return "deny";
        case AceKind::Audit: return "audit";
        case AceKind::Alarm: return "alarm";
        case AceKind::Other: return "other";
    }
    return "other";
}

const char* PrincipalName(PrincipalKind kind) {
    switch (kind) {
        case PrincipalKind::User: return "user";
        case PrincipalKind::Group: return "group";
        case PrincipalKind::Other: return "sid";
    }
    return "sid";
}

std::string Hex(DWORD value, int width) {
    std::ostringstream output;
    output << "0x" << std::uppercase << std::hex << std::setw(width)
           << std::setfill('0') << value;
    return output.str();
}

void PrintAclState(std::ostream& output, const FileAclInfo& info) {
    if (!info.daclPresent) {
        output << "# DACL: absent (unrestricted by the DACL)\n";
    } else if (info.daclNull) {
        output << "# DACL: null (unrestricted by the DACL)\n";
    } else if (info.entries.empty()) {
        output << "# DACL: present, empty (denies access)\n";
    }
    if (info.daclProtected) {
        output << "# DACL inheritance: protected\n";
    }
}

void PrintEntry(std::ostream& output, const Ace& ace, bool inheritableOnly) {
    if (inheritableOnly) {
        output << "inherit:";
    }
    if (ace.hasTrustee) {
        output << KindName(ace.kind) << ":" << PrincipalName(ace.principalKind)
               << ":" << Escape(ace.trusteeName) << ":"
               << Escape(ace.rwx);
    } else {
        output << "windows-ace";
    }
    output << " # type=" << Escape(ace.typeName)
           << " mask=" << Hex(ace.accessMask, 8)
           << " flags=" << Hex(ace.aceFlags, 2)
           << " inherited=" << (ace.isInherited ? "yes" : "no")
           << " inherit-target=" << (ace.isInheritable ? "yes" : "no");
    if (ace.hasTrustee) {
        output << " sid=" << Escape(ace.trusteeSid);
    }
    output << " raw=" << Escape(ace.rawData) << "\n";
}

bool MatchesOptions(const Ace& ace, const Options& options) {
    return options.showInheritable ? ace.isInheritable : options.showAccess;
}

void FormatPosixLike(std::ostream& output, const FileAclInfo& info,
                     const Options& options) {
    if (!options.omitHeader) {
        output << "# file: " << Escape(info.path.native()) << "\n"
               << "# owner: " << Escape(info.ownerName) << "\n"
               << "# owner-sid: " << Escape(info.ownerSid) << "\n"
               << "# group: " << Escape(info.groupName) << "\n"
               << "# group-sid: " << Escape(info.groupSid) << "\n";
    }
    PrintAclState(output, info);

    bool printed = false;
    for (const Ace& ace : info.entries) {
        if (!MatchesOptions(ace, options)) {
            continue;
        }
        PrintEntry(output, ace, options.showInheritable);
        printed = true;
    }
    if (!printed && info.daclPresent && !info.daclNull &&
        !info.entries.empty()) {
        output << "# no ACEs match the selected display mode\n";
    }
    output << "\n";
}

void FormatTabular(std::ostream& output, const FileAclInfo& info,
                   const Options& options) {
    if (!options.omitHeader) {
        output << "# file: " << Escape(info.path.native()) << "\n"
               << "# owner: " << Escape(info.ownerName) << "\n"
               << "# owner-sid: " << Escape(info.ownerSid) << "\n"
               << "# group: " << Escape(info.groupName) << "\n"
               << "# group-sid: " << Escape(info.groupSid) << "\n";
    }
    PrintAclState(output, info);
    if (!options.omitHeader) {
        output << "KIND\tPRINCIPAL\tMASK\tR/W/X\tFLAGS\tSID\tRAW\n";
    }

    bool printed = false;
    for (const Ace& ace : info.entries) {
        if (!MatchesOptions(ace, options)) {
            continue;
        }
        output << KindName(ace.kind) << '\t'
               << (ace.hasTrustee ? PrincipalName(ace.principalKind) : "unknown")
               << ':' << Escape(ace.trusteeName) << '\t'
               << Hex(ace.accessMask, 8) << '\t' << Escape(ace.rwx) << '\t'
               << Hex(ace.aceFlags, 2)
               << (ace.isInherited ? " inherited" : "")
               << (ace.isInheritable ? " inheritable" : "") << '\t'
               << Escape(ace.trusteeSid) << '\t'
               << Escape(ace.typeName) << ':' << Escape(ace.rawData) << '\n';
        printed = true;
    }
    if (!printed && info.daclPresent && !info.daclNull &&
        !info.entries.empty()) {
        output << "# no ACEs match the selected display mode\n";
    }
    output << "\n";
}

}  // namespace

void FormatAcl(std::ostream& output, const FileAclInfo& info,
               const Options& options) {
    if (options.skipBaseOnly && !info.hasExtendedAcl) {
        return;
    }
    if (options.tabular) {
        FormatTabular(output, info, options);
    } else {
        FormatPosixLike(output, info, options);
    }
}

}  // namespace Getfacl

#include "last_format.hpp"

#include <iostream>

int main() {
    const ULONGLONG utc = ISO8601ToTimestamp(L"2025-01-02T03:04:05Z");
    const ULONGLONG offset = ISO8601ToTimestamp(L"2025-01-02T05:04:05+02:00");
    if (!utc || utc != offset) {
        std::cerr << "ISO-8601 offset conversion failed\n";
        return 1;
    }

    const std::wstring xml =
        L"<Data Name='TargetUserName'>A&amp;B</Data><TimeCreated SystemTime=\"2025-01-02T03:04:05Z\"/>";
    if (ExtractXmlData(xml, L"TargetUserName") != L"A&B" ||
        ExtractXmlAttr(xml, L"TimeCreated", L"SystemTime") != L"2025-01-02T03:04:05Z") {
        std::cerr << "XML field/attribute extraction failed\n";
        return 1;
    }

    if (ISO8601ToTimestamp(L"not-a-timestamp") != 0) {
        std::cerr << "invalid timestamp was accepted\n";
        return 1;
    }
    return 0;
}

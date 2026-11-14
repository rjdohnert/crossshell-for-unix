#!/usr/bin/env bash
set -e

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"
ACTION="${1:-build}"

if [ "$ACTION" = "clean" ]; then
    rm -f cmp cmp.exe *.o *.obj *.pdb *.ilk
    echo "[cmp] Clean complete."
    exit 0
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[cmp] Error: clang++ not found in PATH." >&2
    exit 1
fi

SOURCES=(cmp.cpp byte_stream.cpp formatter.cpp file_comparator.cpp arg_parser.cpp help_system.cpp cmp_application.cpp)
echo "[cmp] Compiling with clang++..."
if [[ "$OSTYPE" == "msys" || "$OSTYPE" == "cygwin" || "$OSTYPE" == "win32" ]]; then
    clang++ -std=c++17 -O2 "${SOURCES[@]}" -Wl,/subsystem:console -o cmp.exe
    TARGET="cmp.exe"
else
    clang++ -std=c++17 -O2 "${SOURCES[@]}" -o cmp
    TARGET="cmp"
fi

echo "[cmp] Build successful: $TARGET"
if [ "$ACTION" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/$TARGET"
    echo "[cmp] Installed to ../../bin/$TARGET"
fi

#!/usr/bin/env bash
set -e
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"

if [ "$1" = "clean" ]; then
    rm -f getfacl getfacl.exe *.o *.obj *.pdb *.ilk
    echo "[getfacl] Clean complete."
    exit 0
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[getfacl] Error: clang++ not found in PATH." >&2
    exit 1
fi

echo "[getfacl] Compiling with clang++..."
case "$OSTYPE" in
    msys*|cygwin*|win32*) ;;
    *)
        echo "[getfacl] Error: getfacl requires Windows and the Windows SDK." >&2
        exit 1
        ;;
esac

clang++ -std=c++17 -O2 -DWIN32_LEAN_AND_MEAN -DNOMINMAX getfacl.cpp app.cpp cli.cpp format.cpp win_acl.cpp -ladvapi32 -Wl,/subsystem:console -o getfacl.exe
TARGET="getfacl.exe"

echo "[getfacl] Build successful: $TARGET"

if [ "$1" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/"
    echo "[getfacl] Installed to ../../bin/$TARGET"
fi

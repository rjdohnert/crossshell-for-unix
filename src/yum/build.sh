#!/bin/sh
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
NO_INSTALL=0
for arg in "$@"; do
    case "$arg" in
        clean|--clean) rm -f *.obj *.o yum.exe *.pdb *.ilk; exit 0 ;;
        --no-install) NO_INSTALL=1 ;;
        *) echo "Unknown option: $arg" >&2; exit 1 ;;
    esac
done
if [ ! -f build_sources.txt ]; then
    echo "Missing source manifest: build_sources.txt" >&2
    exit 1
fi
SOURCE_FILES=""
source=""
while IFS= read -r source || [ -n "$source" ]; do
    source=$(printf '%s' "$source" | tr -d '\r')
    [ -n "$source" ] || continue
    if [ ! -f "$source" ]; then
        echo "Missing source module: $source" >&2
        exit 1
    fi
    SOURCE_FILES="$SOURCE_FILES $source"
done < build_sources.txt
for source in *.c; do
    case " $SOURCE_FILES " in
        *" $source "*) ;;
        *) echo "Source module is not listed in build_sources.txt: $source" >&2; exit 1 ;;
    esac
done
if command -v clang >/dev/null 2>&1; then
    clang -std=c17 -O2 -Wall -Wextra $SOURCE_FILES -o yum.exe
elif command -v cl.exe >/dev/null 2>&1; then
    export MSYS_NO_PATHCONV=1
    cl.exe /nologo /std:c17 /TC /O2 /W4 /Fe:yum.exe $SOURCE_FILES
else
    echo "A Windows C compiler is required: clang or cl.exe." >&2
    exit 1
fi
if [ "$NO_INSTALL" -eq 0 ]; then
    mkdir -p ../../bin
    cp -f yum.exe ../../bin/yum.exe
fi
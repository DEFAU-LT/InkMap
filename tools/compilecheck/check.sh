#!/bin/sh
# Syntax-check the plugin sources against the stand-in headers (see README.md).
set -e
cd "$(dirname "$0")/../.."
status=0


# lower-case <windows.h> alias for SKSEMenuFramework.h (case-sensitive file systems only)
alias=$(mktemp -d)
trap 'rm -rf "$alias"' EXIT
printf '#include "%s/tools/compilecheck/stubs/Windows.h"\n' "$(pwd)" > "$alias/windows.h"
for f in src/*.cpp src/engine/*.cpp; do
    if ! g++ -std=c++23 -fsyntax-only -Dnear= -Dfar= -Dsmall=char -fshort-wchar -Wall -Wextra -Wno-unused-parameter -Wno-multichar -Wno-deprecated-declarations \
        "-D__declspec(...)=" "-D__uuidof(x)=(*(REX::W32::GUID*)nullptr)" -D__stdcall= -isystem tools/compilecheck/stubs -Itools/compilecheck/stubs -I"$alias" -Iinclude -Isrc -include include/PCH.h "$f"; then
        echo "FAILED: $f"
        status=1
    fi
done
[ $status -eq 0 ] && echo "compile check: all plugin sources OK"
exit $status

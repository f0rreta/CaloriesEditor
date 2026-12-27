#!/usr/bin/env bash
# Builds build/CaloriesEditor.asi and the ZIP to install. Usage: ./build.sh <VISE folder>
set -euo pipefail
vise=$(realpath "${1:?usage: ./build.sh <VISE folder>}")
cd "$(dirname "$0")"
cxx=${CXX:-x86_64-w64-mingw32-g++-posix}
rm -rf build/package
mkdir -p build/package/plugins
"$cxx" -std=c++20 -O2 -Wall -Wextra -Werror -shared -static -s -I"$vise/sdk/include" \
    src/plugin.cpp -o build/CaloriesEditor.asi
cp build/CaloriesEditor.asi build/package/plugins/
cat LICENSE <(echo) THIRD_PARTY_LICENSES.txt > build/package/LICENSES-CaloriesEditor.txt
rm -f build/CaloriesEditor.zip
(cd build/package && zip -qr ../CaloriesEditor.zip .)
echo "build/CaloriesEditor.zip"

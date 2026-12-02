#!/bin/sh
# Windows (x64) 向けに AreaCut.aux2 をビルドする (Zig の clang を使用)
set -e
cd "$(dirname "$0")"
mkdir -p build
python3 -m ziglang c++ -target x86_64-windows-gnu -shared -O2 -std=c++20 \
  -DUNICODE -D_UNICODE -DNOMINMAX \
  -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
  src/core.cpp src/model.cpp src/host.cpp src/filter.cpp src/editor.cpp src/plugin.cpp \
  -o build/AreaCut.dll \
  -lgdiplus -luser32 -lgdi32 -s
rm -f build/*.lib build/*.pdb
mv -f build/AreaCut.dll build/AreaCut.aux2
echo "built: build/AreaCut.aux2"

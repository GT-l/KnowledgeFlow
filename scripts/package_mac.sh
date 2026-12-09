#!/usr/bin/env bash
# macOS 发版打包：Release 构建 → 测试门禁 → macdeployqt → DMG。
# 产物：dist/KnowledgeFlow-<版本>-macOS-arm64.dmg
#
# 用法：bash scripts/package_mac.sh [--skip-tests]（测试门禁默认开启，不可虚报）
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
QT_DIR="${QT_DIR:-$HOME/Qt/6.9.3/macos}"
BUILD_DIR="$ROOT_DIR/build-release"

VER=$(sed -nE 's/^project\(KnowledgeFlow VERSION ([0-9.]+).*/\1/p' "$ROOT_DIR/CMakeLists.txt")
if [ -z "$VER" ]; then echo "无法从 CMakeLists.txt 解析版本号" >&2; exit 1; fi

echo "== 版本 $VER / Qt $QT_DIR"

cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$QT_DIR"
cmake --build "$BUILD_DIR" --parallel

if [ "${1:-}" != "--skip-tests" ]; then
  echo "== 测试门禁（失败即停止发版）"
  ctest --test-dir "$BUILD_DIR" --output-on-failure --timeout 120
fi

APP="$BUILD_DIR/KnowledgeFlow.app"
test -d "$APP" || { echo "缺少 $APP" >&2; exit 1; }

echo "== macdeployqt"
"$QT_DIR/bin/macdeployqt" "$APP" -no-strip 2>&1 | grep -v "^$" || true

mkdir -p "$ROOT_DIR/dist"
DMG="$ROOT_DIR/dist/KnowledgeFlow-$VER-macOS-arm64.dmg"
echo "== 生成 DMG"
hdiutil create -volname "KnowledgeFlow $VER" -srcfolder "$APP" \
  -ov -format UDZO "$DMG"

echo "== 完成：$DMG"
ls -lh "$DMG"

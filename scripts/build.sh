#!/usr/bin/env bash
# KnowledgeFlow 固定构建入口（macOS 开发机）。
#
# 为什么必须显式 CMAKE_PREFIX_PATH（风险 R1）：PATH 中的 qmake6 指向 Homebrew
# Qt 6.12.1，与项目使用的 6.9.3 不是同一套，不指定会静默配置到错误 Qt。
#
# 用法：
#   bash scripts/build.sh            # 配置 + 构建 + 测试
#   bash scripts/build.sh --no-test  # 仅配置 + 构建
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
QT_DIR="${QT_DIR:-$HOME/Qt/6.9.3/macos}"
BUILD_DIR="$ROOT_DIR/build"

if [ ! -d "$QT_DIR" ]; then
  echo "错误：Qt 目录不存在：$QT_DIR（可用 QT_DIR=... 覆盖）" >&2
  exit 1
fi

cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$QT_DIR"

cmake --build "$BUILD_DIR" --parallel

if [ "${1:-}" != "--no-test" ]; then
  ctest --test-dir "$BUILD_DIR" --output-on-failure
fi

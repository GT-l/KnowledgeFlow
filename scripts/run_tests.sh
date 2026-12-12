#!/usr/bin/env bash
# KnowledgeFlow 全量回归门禁：配置 → 构建 → 0 warning 检查 → CTest → 报告落盘。
#
# 用法：
#   bash scripts/run_tests.sh                       # 使用默认 build/ 与 ~/Qt/6.9.3/macos
#   QT_DIR=/path/to/Qt BUILD_DIR=build-release bash scripts/run_tests.sh
# 注意：BUILD_DIR 必须位于仓库根目录下。仓库外目录会触发 AUTOMOC 相对 include
# 路径错误（G-ENG-04），门禁直接拒绝，不再产出误导性的编译失败。
#
# CI 中由 .github/workflows/ci.yml 调用；任何 push / PR / 手动触发均执行。
# 退出码非 0 表示门禁失败：禁止打包、发版、合入。

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
QT_DIR="${QT_DIR:-${QT_ROOT_DIR:-$HOME/Qt/6.9.3/macos}}"
GENERATOR="${CMAKE_GENERATOR:-Ninja}"
CTEST_TIMEOUT="${CTEST_TIMEOUT:-180}"

# 相对路径按仓库根解析；构建目录必须在仓库内（G-ENG-04 契约）。
if [[ "$BUILD_DIR" != /* && "$BUILD_DIR" != [A-Za-z]:[\\/]* ]]; then
    BUILD_DIR="$ROOT/$BUILD_DIR"
fi
case "$BUILD_DIR" in
    "$ROOT"|"$ROOT"/*) ;;
    *)
        echo "[gate] FAIL: BUILD_DIR 必须位于仓库根目录下：$ROOT"
        echo "[gate] 当前值：$BUILD_DIR"
        exit 1
        ;;
esac

RESULTS="$BUILD_DIR/test-results"
mkdir -p "$RESULTS"
BUILD_LOG="$RESULTS/build.log"
CTEST_LOG="$RESULTS/ctest.log"
JUNIT="$RESULTS/ctest.xml"

echo "[gate] root   = $ROOT"
echo "[gate] build  = $BUILD_DIR"
echo "[gate] Qt     = $QT_DIR"
echo "[gate] generator = $GENERATOR"

cmake -S "$ROOT" -B "$BUILD_DIR" -G "$GENERATOR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$QT_DIR"

cmake --build "$BUILD_DIR" --parallel 2>&1 | tee "$BUILD_LOG"

# ENGINEERING_RULES §1：CI 门禁必须 0 warning（含 MSVC 的 warning Cxxxx 形式）。
if grep -Ein 'warning([[:space:]]+[A-Z]?[0-9]+)?:' "$BUILD_LOG" > "$RESULTS/warnings.txt"; then
    echo "[gate] FAIL: 构建出现编译器告警，按 0-warning 门禁终止。"
    cat "$RESULTS/warnings.txt"
    exit 1
fi

ctest --test-dir "$BUILD_DIR" --output-on-failure --timeout "$CTEST_TIMEOUT" \
    --output-junit "$JUNIT" 2>&1 | tee "$CTEST_LOG"

passed=$(grep -cE 'Test +#[0-9]+: .*\.\.\.\.\.* +Passed' "$CTEST_LOG" || true)
failed=$(grep -cE 'Test +#[0-9]+: .*\*\*\*Failed' "$CTEST_LOG" || true)
total=$(ctest --test-dir "$BUILD_DIR" -N | grep -c 'Test *#' || true)

cat > "$RESULTS/summary.md" <<EOF
# KnowledgeFlow 回归门禁结果

- 时间（UTC）：$(date -u '+%Y-%m-%dT%H:%M:%SZ')
- 提交：$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo unknown)
- 平台：$(uname -s) $(uname -m)
- Qt：$QT_DIR
- 构建告警：0（0-warning 门禁已执行）
- 套件：${passed}/${total} passed，${failed} failed
- 明细：build.log / ctest.log / ctest.xml
EOF

echo "[gate] PASS: ${passed}/${total} 套件通过，0 warning；报告在 $RESULTS"

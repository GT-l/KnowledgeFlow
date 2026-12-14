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

# Qt 运行时目录必须在 PATH 最前：Windows 上常见 PATH 里已有 PortableGit 的
# mingw64/bin，其中的 libstdc++-6.dll / libgcc_s_seh-1.dll 会先于 UCRT64 被加载，
# Qt6Widgets 等 GUI 库会因缺少新版符号直接 0xc0000139（STATUS_ENTRYPOINT_NOT_FOUND）。
# CI 里 Qt 已在 PATH 中，这里只是让本地门禁与 CI 行为一致。
qt_bin="$QT_DIR/bin"
# MSYS2/Git Bash 的 PATH 按 ':' 分隔，直接放 "C:/..." 会被拆成两个无效项，
# 所以先用 cygpath 转成 POSIX 形式再加入。
if [[ "$qt_bin" == [A-Za-z]:[\\/]* ]] && command -v cygpath >/dev/null 2>&1; then
    qt_bin="$(cygpath -u "$qt_bin")"
fi
if [[ -d "$qt_bin" ]]; then
    # 关键：不是「有就跳过」而是「必须排在最前」。PATH 里往往已经有 UCRT64 bin，
    # 但排在 PortableGit 的 mingw64/bin 之后，GUI 套件仍会先加载旧 libstdc++。
    rest="${PATH//"$qt_bin":/}"
    PATH="$qt_bin:$rest"
    unset rest
    export PATH
else
    # 快速失败：QT_DIR 不存在时若继续，CMake 会复用旧缓存的 Qt6_DIR 编译成功，
    # 但运行时 PATH 前置落空 → kf_smoke/kf_ui 等以 0xc0000139 退出，
    # 极易被误判为代码回归（B03 首轮排查耗时即源于此）。宁可当场报错。
    echo "[gate] FAIL: Qt 目录不存在：$QT_DIR"
    echo "[gate] 请显式指定本机 Qt，例如："
    echo "[gate]   QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh"
    echo "[gate] （脚本默认值为 \$HOME/Qt/6.9.3/macos，仅 macOS 车道适用）"
    exit 1
fi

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

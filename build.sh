#!/bin/bash
# 从 C11 源码构建命令行/终端界面，以及 macOS 原生窗口应用。
# 运行程序不需要本脚本；它只负责重新生成可执行文件。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
IMPL_SRC="$ROOT/解释器/源代码"
UI_SRC="$ROOT/界面/源代码"
BIN="$ROOT/解释器/可执行程序/mesa"
APP_BUNDLE="$ROOT/界面/macOS原生应用/Mesa.app"
APP_BIN="$APP_BUNDLE/Contents/MacOS/Mesa"

CC_BIN="${CC:-clang}"
CFLAGS=(-std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
        -I"$IMPL_SRC" -I"$UI_SRC")

mkdir -p "$(dirname "$BIN")" "$APP_BUNDLE/Contents/MacOS"

# 命令行、终端界面、HTTP 接口和语言核心合并为一个可执行文件。
"$CC_BIN" "${CFLAGS[@]}" \
  "$IMPL_SRC/main.c" "$IMPL_SRC/lang.c" "$UI_SRC/tui.c" \
  "$IMPL_SRC/server.c" "$IMPL_SRC/examples_data.c" \
  -lm -lpthread -o "$BIN"

# 原生 macOS 窗口与语言核心链接，不依赖任何网页运行时。
"$CC_BIN" "${CFLAGS[@]}" \
  "$UI_SRC/gui_macos.c" "$IMPL_SRC/lang.c" "$IMPL_SRC/examples_data.c" \
  -framework AppKit -lobjc -o "$APP_BIN"
chmod +x "$BIN" "$APP_BIN"

# 本地临时签名让重新构建的 .app 可以直接双击打开。
if command -v codesign >/dev/null 2>&1; then
  codesign --force --deep --sign - "$APP_BUNDLE" >/dev/null 2>&1 || true
fi

echo "已构建: $BIN"
echo "已构建: $APP_BUNDLE"

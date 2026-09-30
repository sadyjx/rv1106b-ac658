#!/bin/sh
# 在 ac658 根目录并行构建。额外参数会传给 make，例如 ./build.sh clean
set -e
cd "$(dirname "$0")"
exec make -j"$(nproc)" "$@"

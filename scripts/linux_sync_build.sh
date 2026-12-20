#!/usr/bin/env bash
# 개발용: /src 를 /work 로 동기화하고 preset 하나를 빌드 (-k 0) · 시험한다.  linux_sync_build.sh <configure> <config>
set -uo pipefail
mkdir -p /work && cd /src && tar --exclude=./build --exclude=./out -cf - . | (cd /work && tar xf -)
cd /work
cmake --preset "$1" > /tmp/cfg-$1.log 2>&1 || { tail -30 /tmp/cfg-$1.log; exit 1; }
cmake --build build/$1 --config "$2" -- -k 0 2>&1 | grep -E "error|warning:" | sort | uniq -c | sort -rn | head -40
ctest --test-dir build/$1 -C "$2" --output-on-failure 2>&1 | tail -${3:-25}

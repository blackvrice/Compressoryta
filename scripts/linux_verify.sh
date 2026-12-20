#!/usr/bin/env bash
# Linux 검증 (Docker 등 깨끗한 Ubuntu 에서): 소스를 복사해 GCC · Clang · ASan+UBSan 빌드 · 시험 · 패키지 · 소비자 검증.
#   docker run --rm -v <repo>:/src:ro -v <out>:/out ubuntu:24.04 bash /src/scripts/linux_verify.sh
# 결과 로그 · 패키지는 /out 에 남는다.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends cmake ninja-build g++ clang python3 gzip zstd lz4 ca-certificates file binutils >/dev/null
# clang 의 ASan/UBSan 런타임 (Ubuntu 는 clang 패키지에 포함하지 않는다)
apt-get install -y -qq --no-install-recommends "libclang-rt-$(clang --version | grep -oE '[0-9]+' | head -1)-dev" >/dev/null || true
mkdir -p /out
{
  echo "os: $(. /etc/os-release; echo "$PRETTY_NAME")"; echo "arch: $(uname -m)"
  echo "gcc: $(g++ --version | head -1)"; echo "clang: $(clang++ --version | head -1)"
  echo "cmake: $(cmake --version | head -1)"; echo "python: $(python3 --version)"
  echo "gzip: $(gzip --version | head -1)"; echo "zstd: $(zstd --version)"; echo "lz4: $(lz4 --version 2>&1 | head -1)"
} | tee /out/environment.txt
rm -rf /work && mkdir /work && cp -r /src/. /work/ && rm -rf /work/build /work/out
cd /work
status=0
run_preset() {  # configure-preset build-preset test-preset
  local log="/out/$1.log"
  echo "=== $1" | tee "$log"
  if cmake --preset "$1" >>"$log" 2>&1 && cmake --build --preset "$2" >>"$log" 2>&1; then
    if ctest --preset "$3" --output-on-failure >>"$log" 2>&1; then echo "PASS $1" | tee -a /out/summary.txt
    else echo "FAIL(test) $1" | tee -a /out/summary.txt; status=1; fi
  else echo "FAIL(build) $1" | tee -a /out/summary.txt; status=1; fi
  grep -E "tests passed|\[(PASS|FAIL|SKIPPED)|summary:" "$log" | tee -a /out/summary.txt || true
}
: > /out/summary.txt
run_preset linux-gcc linux-gcc-release linux-gcc-release
run_preset linux-gcc linux-gcc-debug linux-gcc-debug
run_preset linux-clang linux-clang-debug linux-clang-debug
run_preset linux-clang-asan linux-clang-asan-debug linux-clang-asan-debug
run_preset linux-gcc-shared linux-gcc-shared-release linux-gcc-shared-release
# 패키지 + 소비자 (정적 · 공유, Release 만 — Linux 단일 구성 패키지)
for p in linux-gcc linux-gcc-shared; do
  if cmake -DPRESET=$p -DCONFIGS=Release -DOUTPUT_DIR=/out/packages -P tools/package.cmake > /out/package-$p.log 2>&1; then
    echo "PASS package $p" | tee -a /out/summary.txt
  else echo "FAIL package $p" | tee -a /out/summary.txt; status=1; fi
done
for d in /out/packages/*/; do
  n=$(basename "$d")
  if cmake -DPACKAGE_DIR="$d" -DCONFIGS=Release -DWORK_DIR=/work/build -P tools/test_consumer.cmake > "/out/consumer-$n.log" 2>&1; then
    echo "PASS consumer $n" | tee -a /out/summary.txt
  else echo "FAIL consumer $n" | tee -a /out/summary.txt; status=1; fi
done
# 패키지 라이브러리에 서드파티 심볼이 내보내지지 않았는가 (공유)
so=$(ls /out/packages/*shared/lib/libCompressoryta.so.* 2>/dev/null | head -1 || true)
if [ -n "$so" ]; then
  nm -D --defined-only "$so" | awk '{print $3}' | grep -E '^(ZSTD_|LZ4|z_|deflate|inflate|XXH|CMPR_LZ4_)' > /out/leaked-symbols.txt || true
  echo "exported third-party symbols: $(wc -l < /out/leaked-symbols.txt)" | tee -a /out/summary.txt
  echo "exported cmpr_ C symbols: $(nm -D --defined-only "$so" | grep -c ' cmpr_')" | tee -a /out/summary.txt
fi
cmake --build build/linux-gcc --config Release --target compressoryta_bench >/dev/null 2>&1 || true
bench=$(find build/linux-gcc -name compressoryta_bench -type f | head -1)
if [ -n "$bench" ]; then
  "$bench" --sizes 64K,1M,16M --types text,json,random --min-time 0.1 --markdown /out/bench-linux-gcc.md > /out/bench-linux-gcc.log 2>&1 || true
fi
exit $status

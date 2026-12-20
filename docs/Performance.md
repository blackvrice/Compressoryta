# Performance (measured)

이 문서의 모든 수치는 **실제로 측정한 값** 이다. 측정하지 않은 환경 · codec 의 수치는 쓰지 않는다.

## 측정 환경

| 항목 | 값 |
|---|---|
| CPU | Intel Core i7-14700K (20 코어 / 28 스레드), 단일 스레드 측정 |
| 메모리 | 63.8 GiB |
| OS · 컴파일러 | Windows 11 Pro x64, MSVC 19.44, `windows-msvc` Release (`/O2`), 정적 라이브러리 |
| 날짜 | 2026-12-20, 다른 빌드 · 컨테이너가 돌지 않는 상태 |
| 도구 | `compressoryta_bench` (benchmarks/bench_main.cpp) — 원본 데이터: benchmarks/results/*.json · *.md · *.log |

```powershell
.\build\windows-msvc\benchmarks\Release\compressoryta_bench.exe --min-time 0.15 --json benchmarks\results\windows-x64-msvc-release.json --markdown benchmarks\results\windows-x64-msvc-release.md
.\build\windows-msvc\benchmarks\Release\compressoryta_bench.exe --sizes 64M,256M --types text,random --codecs lz4,zstd,gzip --min-time 0.1 --markdown benchmarks\results\windows-x64-msvc-release-large.md
.\build\windows-msvc\benchmarks\Release\compressoryta_bench.exe --sizes 1M --types text,json,log --levels all --min-time 0.05 --markdown benchmarks\results\windows-x64-msvc-release-levels.md
```

### 정의

- **Compression Ratio** = Original Size / Compressed Size (클수록 좋다, 1 미만 = 커졌다)
- **Space Saving (%)** = (1 − Compressed Size / Original Size) × 100 (음수 = 커졌다)
- 빈 데이터 (0 바이트) 는 ratio 1, saving 0 으로 따로 처리한다 (0 으로 나누지 않는다).
- 처리량 MiB/s = 원본 크기 / 호출 시간 (압축 · 해제 모두 **원본** 기준). 지연 = 한 호출의 벽시계 시간, P50/P95/P99.
- 반복: 데이터마다 준비 호출 뒤 `--min-time` 초 이상 반복. 한 줄마다 새 Context (재사용 Context 의 정상 상태를 측정).
- **peak mem** = 그 호출 동안 codec 작업 메모리의 최대 동시 사용량 (Allocator 경유 — 결과 버퍼 · 입력 제외).
- **allocs/call** = 준비 호출 이후 호출당 Allocator 할당 수 (Context 재사용 효과).
- 데이터: 생성기로 만든 결정적 합성 데이터 (text · json · xml · log · game-state · raw-image16 (노이즈 있는 16 비트 영상) · repeated · random ·
  precompressed (zstd 로 압축된 데이터)) + cpp-source (이 저장소의 src/ · include/ 실제 소스, 약 0.5 MB 이므로 그보다 큰 크기는 측정하지 않음).
  **실제 데이터의 압축률은 다르다** — 자기 데이터로 `compressoryta-cli benchmark <file>` 를 실행해 볼 것.
- 기본 수준: LZ4 0 · Zstd 3 · DEFLATE 계열 6. (Nova 소스 코드 데이터 유형은 저장소가 없어 측정하지 않음.)

## 1 MiB — codec 별 (기본 수준)

압축률 (ratio) · 압축 MiB/s · 해제 MiB/s

| 데이터 | store | lz4-block | lz4 (frame) | zstd 3 | deflate 6 | zlib 6 | gzip 6 |
|---|---|---|---|---|---|---|---|
| text | 1.000 | 2.108 · 579 · 2355 | 2.107 · 582 · 2455 | 3.867 · 275 · 859 | 4.052 · 12.0 · 525 | 4.052 · 11.6 · 450 | 4.052 · 11.8 · 462 |
| json | 1.000 | 3.134 · 670 · 4297 | 3.132 · 577 · 4748 | 4.825 · 269 · 1090 | 4.964 · 38.5 · 673 | 4.964 · 33.4 · 563 | 4.964 · 38.8 · 579 |
| xml | 1.000 | 3.789 · 1043 · 4936 | 3.787 · 925 · 5174 | 6.601 · 426 · 1371 | 6.705 · 73.2 · 786 | 6.704 · 71.2 · 662 | 6.704 · 71.0 · 679 |
| log | 1.000 | 3.505 · 711 · 4164 | 3.503 · 666 · 4247 | 5.243 · 326 · 1159 | 5.516 · 41.2 · 658 | 5.516 · 38.9 · 554 | 5.515 · 39.9 · 549 |
| game-state | 1.000 | 1.784 · 579 · 4017 | 1.784 · 570 · 4085 | 3.329 · 233 · 800 | 2.911 · 21.4 · 413 | 2.911 · 20.9 · 373 | 2.911 · 21.1 · 382 |
| raw-image16 | 1.000 | 0.996 · 12921 · 27205 | 1.000 · 3361 · 29007 | 1.104 · 297 · 973 | 1.157 · 26.9 · 277 | 1.157 · 25.8 · 249 | 1.157 · 26.7 · 251 |
| repeated | 1.000 | 253.4 · 13299 · 34952 | 238.3 · 15596 · 32385 | 8886 · 8510 · 6693 | 508.3 · 210 · 3979 | 506.8 · 246 · 1727 | 503.9 · 236 · 1837 |
| random | 1.000 | 0.996 · 14261 · 23374 | 1.000 · 3794 · 25896 | 1.000 · 4200 · 29058 | 1.000 · 40.7 · 26365 | 1.000 · 40.1 · 2852 | 1.000 · 40.8 · 3305 |
| precompressed | 1.000 | 0.996 · 15952 · 26082 | 1.000 · 3894 · 30020 | 1.000 · 3979 · 19488 | 1.000 · 40.0 · 26843 | 1.000 · 40.8 · 2828 | 1.000 · 40.8 · 3236 |
| cpp-source (256 KiB) | 1.000 | 2.923 · 566 · 3770 | 2.922 · 541 · 3844 | 4.367 · 287 · 995 | 4.561 · 35.9 · 517 | 4.560 · 37.1 · 443 | 4.559 · 36.4 · 448 |

Store 처리량은 memcpy 수준 (1 MiB 에서 20~30 GiB/s).

## 크기에 따른 변화 (json, 기본 수준)

| 크기 | lz4 frame ratio | zstd 3 ratio | gzip 6 ratio | zstd 3 압축 P50 µs | zstd 3 해제 P50 µs | lz4 압축 P50 µs | lz4 해제 P50 µs |
|---|---|---|---|---|---|---|---|
| 64 B | **0.736** (87 B) | **0.877** (73 B) | **0.762** (84 B) | 2.4 | 0.2 | 0.2 | 0.2 |
| 1 KiB | 2.073 | 3.103 | 3.141 | 5.2 | 2.1 | 1.0 | 0.3 |
| 64 KiB | 2.901 | 4.857 | 4.779 | 171 | 55.6 | 79.6 | 15.7 |
| 1 MiB | 3.132 | 4.825 | 4.964 | 3554 | 905 | 1720 | 205 |
| 16 MiB | 3.177 | 4.821 | 5.037 | 58791 | 16109 | 25238 | 6582 |

→ 64 바이트 메시지는 모든 형식에서 **커진다** (프레임 헤더 · 체크섬 오버헤드). 작은 메시지에는 임계값 · Store fallback 을 둔다 (0.4.0 Auto 전까지 호출하는 쪽에서).
LZ4 Block (헤더 없음) 은 64 B json 에서 66 B (0.970).

## 대용량 (64 · 256 MiB)

| 데이터 | 크기 | codec | ratio | 압축 MiB/s | 해제 MiB/s |
|---|---|---|---|---|---|
| text | 64 MiB | lz4 | 2.110 | 594.8 | 2132.9 |
| text | 64 MiB | zstd 3 | 3.884 | 264.4 | 846.6 |
| text | 64 MiB | gzip 6 | 4.063 | 11.6 | 457.9 |
| text | 256 MiB | lz4 | 2.110 | 572.0 | 2277.7 |
| text | 256 MiB | zstd 3 | 3.884 | 251.8 | 820.3 |
| text | 256 MiB | gzip 6 | 4.063 | 11.3 | 443.9 |
| random | 256 MiB | lz4 | 1.000 | 2332.0 | 3629.9 |
| random | 256 MiB | zstd 3 | 1.000 | 2131.2 | 3599.4 |
| random | 256 MiB | gzip 6 | 1.000 | 39.6 | 1833.3 |

1 GiB 는 측정하지 않았다 (`--large` 로 실행 가능).

## 수준별 (json 1 MiB)

| codec · 수준 | ratio | 압축 MiB/s | 해제 MiB/s | 압축 peak mem |
|---|---|---|---|---|
| lz4 0 | 3.132 | 475.1 | 3977.7 | 144 KiB |
| lz4 1 | 3.132 | 538.4 | 4539.8 | 144 KiB |
| lz4 12 (HC 최대) | 3.970 | 8.3 | 3696.8 | 448 KiB |
| zstd 1 | 5.173 | 394.7 | 1085.8 | 569 KiB |
| zstd 3 | 4.825 | 308.8 | 1077.6 | 1.24 MiB |
| zstd 22 | 6.271 | 1.0 | 1158.4 | 17.3 MiB |
| gzip 1 | 4.037 | 126.5 | 516.4 | 262 KiB |
| gzip 6 | 4.964 | 37.2 | 537.9 | 262 KiB |
| gzip 9 | 5.127 | 10.8 | 557.4 | 262 KiB |

zstd 1 이 이 json 에서 zstd 3 보다 압축률이 높은 것은 libzstd 자체의 동작이다 — 같은 데이터 · 수준에서 Compressoryta 출력이 독립 libzstd 1.5.7
(Python `compression.zstd`) 출력과 **바이트 단위로 같음** 을 확인했다 (수준 1 · 3 · 9 · 19). 해제 속도는 수준과 거의 무관하다.
수준별 전체 표 (text · log 포함): benchmarks/results/windows-x64-msvc-release-levels.md.

## 메모리

| codec | 압축 peak (1 MiB 입력) | 해제 peak | 비고 |
|---|---|---|---|
| store | 0 | 0 | |
| lz4-block | 16 KiB | 0 | 해제는 작업 메모리 없음 |
| lz4 frame | 144 KiB (1 KiB 입력: 16 KiB) | 256 KiB (1 KiB: 128 KiB) | 블록 버퍼 (기본 64 KiB 블록) |
| zstd 3 | 1.24 MiB (64 KiB 입력: 649 KiB, 64 B: 26 KiB) | 94 KiB | 크기를 아는 한 번 해제는 창 버퍼 없이 출력에 직접 |
| zstd 22 | 17.3 MiB | — | |
| deflate 계열 | 262 KiB | 7 KiB (zlib · gzip) / 39 KiB (raw) | |

**재사용 Context 의 호출당 할당 수: 모든 codec · 크기에서 0.00** (준비 호출 이후) — codec 상태 캐시가 동작한다.
스트리밍 · 파일 API 의 메모리는 입력 크기와 무관하다 (파일 시험: 40 MiB 파일을 `maxMemoryUsage` 안에서 처리).

## 관찰 · 알려진 성능 문제

- **DEFLATE 계열 압축이 느리다**: text 에서 11~12 MiB/s (다른 데이터 21~73 MiB/s, zstd 3 은 같은 text 에서 275 MiB/s 로 약 23 배 빠르고 압축률 차이 4.6%).
  내장 zlib 1.4 의 표준 동작으로 보이나 다른 zlib 구현과 같은 데이터로 비교하지는 않았다 (Unverified). 0.8.0 에서 zlib-ng 선택 옵션을 검토.
  새 데이터에는 zstd 를 권장하고 DEFLATE 계열은 호환이 필요할 때 쓴다.
- zlib · gzip 해제는 압축 안 되는 데이터에서 ~3 GiB/s 로 raw DEFLATE (~26 GiB/s, 저장 블록 = 복사) 보다 느리다 — Adler-32 / CRC32 계산 비용.
- LZ4 Frame 은 압축 안 되는 데이터에서 LZ4 Block 보다 압축이 느리다 (3.8 vs 14 GiB/s): 블록 단위 체크 · 비압축 블록 복사.
- 단일 스레드 수치다. 병렬 처리는 0.3.0.

## Linux (Docker) · 컴파일러에 따른 차이

같은 i7-14700K 에서 Ubuntu 26.04 Docker (WSL2) · GCC 15.2 Release (`linux-gcc`) 로 측정 (원본: benchmarks/results/linux-x64-gcc15-docker-release.md).
**압축 결과 크기는 MSVC 빌드와 바이트 수까지 같다** (결정적 출력). 처리량만 다르다:

| 1 MiB | MSVC 19.44 압축 / 해제 MiB/s | GCC 15.2 (Docker) 압축 / 해제 MiB/s |
|---|---|---|
| json · lz4 frame | 577 / 4748 | 986 / 7415 |
| json · zstd 3 | 269 / 1090 | 563 / 2578 |
| json · gzip 6 | 38.8 / 579 | 66.6 / 764 |
| text · zstd 3 | 275 / 859 | 499 / 2317 |
| text · gzip 6 | 11.8 / 462 | 21.3 / 598 |

GCC 빌드가 zstd 에서 1.8~2.7 배 빠르다. 원인은 조사하지 않았다 (가설: zstd 의 BMI2 동적 디스패치 · 분기 힌트가 GCC/Clang 에서만 켜진다).
Windows 에서 clang-cl 빌드 · MSVC 최적화 옵션 비교를 0.8.0 에서 측정한다 (현재 Unverified). Docker/WSL2 위의 측정이므로 네이티브 Linux 수치로 보지 않는다.

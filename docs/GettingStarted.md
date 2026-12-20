# Getting Started

## 1. 패키지 사용 (권장)

바이너리 패키지 (`Compressoryta-0.1.0-<platform>.zip|tar.gz`) 를 풀고 CMake 에 경로를 알려 준다.

```cmake
find_package(Compressoryta 0.1 CONFIG REQUIRED)
target_link_libraries(MyApplication PRIVATE Compressoryta::Compressoryta)
```

```powershell
cmake -S . -B build -DCMAKE_PREFIX_PATH=C:/sdk/Compressoryta-0.1.0-windows-x64-msvc
```

정적 패키지도 소비자 쪽에 추가 의존성이 없다 (서드파티 압축 라이브러리가 라이브러리 안에 들어 있다).
공유 패키지는 Windows 에서 `bin/Compressoryta.dll` (Debug: `Compressorytad.dll`) 을 실행 파일 옆에 둔다.

## 2. 압축 · 해제

```cpp
#include <compressoryta/Compressoryta.hpp>
namespace cmpr = compressoryta;

std::string text = "...";
cmpr::CompressionOptions opt;                 // 기본 Zstandard, 기본 수준 (3)
auto packed = cmpr::compress(cmpr::asBytes(text), opt);
if (!packed) { std::puts(packed.error().describe().c_str()); return; }

cmpr::DecompressionOptions d;
d.format = opt.format;                        // 또는 cmpr::detectFormat(*packed)
auto plain = cmpr::decompress(*packed, d);    // Result<std::vector<std::byte>>
```

- 형식 선택: `opt.format = cmpr::CompressionFormat::Lz4Frame;` · 수준: `opt.level = 9;`
- 용도별 정책: `auto opt = cmpr::optionsForProfile(cmpr::CompressionProfile::Network);`
- 여러 번 쓴다면 `cmpr::CompressionContext ctx;` 를 만들어 `ctx.compress(...)` (codec 상태 재사용, 스레드마다 하나).
- 받은 데이터는 신뢰하지 않는다: `d.limits.maxOutputSize` 를 용도에 맞게 낮춘다 (기본 1 GiB). docs/ResourceLimits.md

## 3. 예제

`examples/` (패키지에는 `share/compressoryta/examples/`): basic · memory_buffer · streaming · file ·
network_message · algorithm_comparison · c_api.c. 패키지만으로 단독 빌드된다:

```powershell
cmake -S share/compressoryta/examples -B build-examples -DCMAKE_PREFIX_PATH=<package>
```

## 4. CLI

```powershell
compressoryta-cli compress input.bin output.zst --codec zstd --level 19
compressoryta-cli decompress output.zst restored.bin
compressoryta-cli info output.zst
compressoryta-cli benchmark input.bin
compressoryta-cli list-codecs
```

기존 출력 파일은 `--force` 없이 덮어쓰지 않는다. 종료 코드: 0 성공 · 1 처리 실패 · 2 사용법 오류.

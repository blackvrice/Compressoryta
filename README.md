# Compressoryta

크로스 플랫폼 C++23 범용 **무손실** 데이터 압축 SDK. 여러 압축 형식을 하나의 API (C++ · C ABI) 로 제공하고,
메모리 · 스트리밍 · 파일 처리와 신뢰할 수 없는 입력에 대한 리소스 제한을 지원한다.

- 버전 **0.1.0** · namespace `compressoryta` · MIT License
- 형식: **Store · LZ4 Block · LZ4 Frame (+HC) · Zstandard · Raw DEFLATE · zlib · gzip** — 표준 형식 그대로 (외부 도구와 호환)
- 플랫폼: Windows x64 (MSVC) · Linux x64 (GCC · Clang) 검증 / macOS · ARM64 · clang-cl 은 Unverified (docs/Compatibility.md)
- 정적 · 공유 라이브러리, 서드파티 (lz4 · zstd · zlib · xxHash) 를 내장해 **전이 의존성 없음**

```cpp
#include <compressoryta/Compressoryta.hpp>
namespace cmpr = compressoryta;

auto packed = cmpr::compress(cmpr::asBytes(text), cmpr::optionsForProfile(cmpr::CompressionProfile::Balanced).value());
auto plain  = cmpr::decompress(*packed, cmpr::DecompressionOptions{.format = cmpr::CompressionFormat::Zstd});
```

```cmake
find_package(Compressoryta 0.1 CONFIG REQUIRED)
target_link_libraries(MyApplication PRIVATE Compressoryta::Compressoryta)
```

```powershell
compressoryta-cli compress input.bin output.zst --codec zstd --level 19
compressoryta-cli decompress output.zst restored.bin
```

## 기능 상태 (0.1.0)

| 기능 | 상태 |
|---|---|
| Core · Registry · Profiles · 메모리 API · 사용자 버퍼 · Allocator | Implemented |
| Streaming · 단일 파일 압축 · 리소스 제한 · Checksum | Implemented |
| C ABI (초기) · CLI | Implemented |
| 바이너리 패키지 · 외부 Consumer 검증 | Implemented (Windows x64 · Linux x64) |
| CI (GitHub Actions) | Partially Implemented — 작성됨, 실행 Unverified |
| Compressoryta Frame · Chunk · Dictionary · Parallel · Async · Auto · Delta · GPU · Brotli · LZMA | Planned (ROADMAP.md) |

## 문서

| | |
|---|---|
| 시작 | [GettingStarted](docs/GettingStarted.md) · [Build](docs/Build.md) · [Installation](docs/Installation.md) |
| 설계 | [Architecture](docs/Architecture.md) · [CompressionAlgorithms](docs/CompressionAlgorithms.md) · [CompressionProfiles](docs/CompressionProfiles.md) |
| API | [Streaming](docs/Streaming.md) · [FileCompression](docs/FileCompression.md) · [Checksum](docs/Checksum.md) · [C_API](docs/C_API.md) |
| 안정성 | [ResourceLimits](docs/ResourceLimits.md) · [MemoryManagement](docs/MemoryManagement.md) · [ThreadSafety](docs/ThreadSafety.md) |
| 운영 | [Performance](docs/Performance.md) · [Dependencies](docs/Dependencies.md) · [Compatibility](docs/Compatibility.md) · [Versioning](docs/Versioning.md) |
| 예정 | [FrameFormat](docs/FrameFormat.md) · [ChunkCompression](docs/ChunkCompression.md) · [Dictionary](docs/Dictionary.md) |

[CHANGELOG](CHANGELOG.md) · [ROADMAP](ROADMAP.md) · [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md)

## 빌드

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release
```

Linux: `linux-gcc` · `linux-clang` · `linux-clang-asan` (ASan + UBSan) · `linux-gcc-shared`. 자세한 내용은 docs/Build.md.

## 보안 메모

외부에서 받은 압축 데이터는 신뢰하지 않는다 — 기본 출력 제한 1 GiB, 용도에 맞게 `limits.maxOutputSize` 를 낮춘다.
체크섬은 우발적 손상만 검출하며 **인증 · 변조 방지가 아니다** (docs/Checksum.md).

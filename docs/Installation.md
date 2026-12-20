# Installation · Binary Package

## 패키지 배치

```
Compressoryta-0.1.0-<os>-<arch>-<compiler>[-shared]/
├── include/compressoryta/...        공개 헤더 (UTF-8 BOM, 생성된 core/Version.hpp 포함)
├── lib/                             Compressoryta.lib · Compressorytad.lib (Windows) / libCompressoryta.a|.so (Linux)
├── bin/                             Compressoryta.dll · Compressorytad.dll(+pdb) (Windows 공유) · compressoryta-cli
├── share/cmake/Compressoryta/       CompressorytaConfig.cmake · ConfigVersion · Targets(-debug/-release)
├── share/compressoryta/examples/    단독 빌드되는 예제 프로젝트
├── licenses/                        LICENSE · THIRD_PARTY_NOTICES.md · lz4 · zstd · zlib · xxhash · dependencies.json
├── docs/                            이 문서들
├── README.md · CHANGELOG.md · VERSION
├── manifest.json                    버전 · 플랫폼 · 컴파일러 · 구성 · codec · C ABI · 내장 서드파티 · 파일 SHA-256
└── checksums.sha256                 모든 파일의 SHA-256
```

Windows 패키지는 Debug + Release 를 함께 담는다 (Debug 접미사 `d`, MSVC 런타임 `/MD` · `/MDd`).
Linux 패키지는 Release 만 담는다 (단일 구성).

## 소비

```cmake
find_package(Compressoryta 0.1 CONFIG REQUIRED)   # 0.1.x 만 호환 (SameMinorVersion)
target_link_libraries(app PRIVATE Compressoryta::Compressoryta)
```

Config 가 정의하는 변수: `Compressoryta_SHARED`, `Compressoryta_PLATFORM_ID`, `Compressoryta_C_ABI_VERSION`,
`COMPRESSORYTA_ENABLE_LZ4|ZSTD|DEFLATE|C_API`.

- 정적 링크: 전이 의존성 없음 (서드파티는 `Compressoryta.lib` 안). C 소비자는 C++ 표준 라이브러리를 함께 링크해야 한다
  (CMake 에서는 `LINKER_LANGUAGE CXX`). 
- 공유: 공개 C++ 심볼과 `cmpr_*` C 함수만 내보낸다.
- MSVC 에서는 대상이 `/utf-8` 을 소비자에게 전파한다 (헤더 주석이 한국어 UTF-8).

## 검증

`tools/test_consumer.cmake` 는 압축을 푼 패키지 폴더만으로 다음을 실제로 빌드 · 실행한다:
체크섬 검증 → `tests/consumer` (C++ 소비자 + 순수 C 소비자, Debug · Release) → 패키지의 예제 프로젝트 →
패키지의 `compressoryta-cli` 압축 왕복. 결과는 docs/Compatibility.md.

# Compression Profiles

`optionsForProfile(profile)` 은 용도에 맞는 `CompressionOptions` (형식 · 수준 · 체크섬) 를 돌려준다.
각 profile 은 우선순위 목록을 가지며 **이 빌드에 있는 첫 codec** 을 고른다 (예: Zstd 를 끈 빌드에서 Balanced → zlib 6).
압축 codec 이 하나도 없으면 (Store 만 있는 최소 빌드) `UnsupportedFormat`.

| Profile | 1순위 | 2순위 | 3순위 | 형식 체크섬 | 의도 |
|---|---|---|---|---|---|
| None | Store | | | — | 압축 안 함 |
| Fastest | LZ4 Frame −1 (가속 2) | Zstd −5 | zlib 1 | — | 최소 CPU |
| Fast | LZ4 Frame 0 | Zstd 1 | zlib 1 | — | 빠른 압축 |
| Balanced | Zstd 3 | zlib 6 | LZ4 HC 9 | — | 범용 기본값 |
| High | Zstd 9 | zlib 9 | LZ4 HC 12 | — | 높은 압축률 |
| Maximum | Zstd 19 | zlib 9 | LZ4 HC 12 | O | 최대 압축률 (느림) |
| Realtime | LZ4 Frame 0 | Zstd 1 | zlib 1 | — | 저지연 |
| Network | Zstd 1 | LZ4 Frame 0 | zlib 1 | — | 네트워크 메시지 (낮은 수준 Zstd) |
| GameAsset | LZ4 HC 9 (Frame) | Zstd 12 | zlib 9 | — | 한 번 압축, 자주 빠르게 해제 |
| Storage | Zstd 12 | zlib 9 | LZ4 HC 9 | O | 저장 공간 |
| Distribution | Zstd 19 | zlib 9 | LZ4 HC 12 | O | 배포 패키지 (LZMA2 는 0.2.0 에서 검토) |
| Auto | — | | | | **Planned (0.4.0)** — 지금은 `UnsupportedOperation` |

- 이름: `profileName` / `profileFromName` ("game-asset", "gameasset", "game_asset" 모두 인식, 대소문자 무시).
- 결과는 그냥 `CompressionOptions` 다 — `level` · `limits` 등을 고쳐 써도 된다. 알고리즘과 수준을 직접 지정할 수도 있다.
- 현재 표는 **초기 정책** 이다. 실제 측정값 (docs/Performance.md) 을 바탕으로 0.4.0 Adaptive 에서 다듬는다.
  예: 이 환경 측정에서 Zstd 3 은 json · text 1 MiB 에서 zlib 6 보다 8~24 배 빠르게 압축하면서 압축률 차이는 3~5% 였다.
- 작은 메시지에서는 압축이 오히려 커질 수 있다. Auto 가 없는 0.1.0 에서는 호출하는 쪽이 임계값 (예: 128 바이트 미만은 원본) 과
  "줄지 않으면 원본" 정책을 둔다 — examples/network_message.cpp.

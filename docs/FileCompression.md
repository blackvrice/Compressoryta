# File Compression

`compressFile(input, output, CompressionOptions, FileOptions)` · `decompressFile(input, output, DecompressionOptions, FileOptions)`
— 스트리밍으로 처리하므로 파일 크기에 상관없이 메모리 사용량이 일정하다 (버퍼 `bufferSize`, 기본 256 KiB + codec 상태). **Implemented**

## 안전한 출력

1. 출력과 같은 폴더에 임시 파일 `<output>.cmpr-tmp-<random>` 를 만든다.
2. 모든 데이터를 쓰고, 해제라면 스트림이 정상 완료 (`finish`) 되었는지 확인하고, 파일을 닫는다.
3. 그 다음에만 이름을 바꿔 출력으로 교체한다 (Windows 는 잠깐 잠긴 파일에 재시도).
4. 오류 · 취소 · 잘린 입력이면 임시 파일을 지운다 — **불완전한 결과물이 정상 파일로 남지 않는다**. 기존 출력 파일도 그대로 남는다.

## 정책

| 항목 | 동작 |
|---|---|
| 원본 파일 | 항상 유지 (지우지 않는다) |
| 기존 출력 | `overwrite = false` (기본) 면 `FileExists` |
| 입력 없음 | `NotFound` |
| 입력 = 출력, 폴더 | `InvalidArgument` |
| 출력 폴더 없음 · 쓰기 실패 | `IoError` |
| LZ4 Block | `UnsupportedOperation` (크기 정보가 없는 형식 — LZ4 Frame 을 쓴다) |
| 진행률 | `onProgress(FileProgress{bytesRead, totalInput, bytesWritten})` 가 버퍼마다. `false` 를 돌려주면 `Cancelled` |
| 취소 | `FileOptions::cancellation` (다른 스레드에서 `CancellationToken::cancel()`) → `Cancelled` |
| 출력 제한 | `ResourceLimits::forFiles()` 를 권장 (출력 무제한, 메모리 · 창 제한 유지). 기본 `DecompressionOptions` 는 1 GiB 출력 제한 |

결과 `FileResult{format, inputSize, outputSize, frameCount, seconds}`.

디렉터리 · 여러 파일 · 권한 · 심볼릭 링크를 다루는 Archive 는 범위 밖이다 (향후 별도 SDK).
Windows 경로는 `std::filesystem::path` (와이드 문자) 로 열어 한글 등 유니코드 경로를 지원한다.

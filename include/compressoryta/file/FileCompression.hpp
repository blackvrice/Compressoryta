#pragma once
// 단일 파일 압축 · 해제 (스트리밍 — 파일 전체를 메모리에 올리지 않는다). docs/FileCompression.md
//
// - 원본 파일은 지우거나 바꾸지 않는다.
// - 출력은 같은 폴더의 임시 파일 (<출력>.cmpr-tmp-<난수>) 에 쓴 뒤 끝에 rename 으로 바꿔 넣는다.
//   도중에 실패 · 취소되면 임시 파일을 지운다 — 불완전한 결과가 정상 출력 이름으로 남지 않는다.
// - 출력 파일이 이미 있으면 FileExists (overwrite = true 일 때만 바꾼다).
// - 입력과 출력이 같은 파일이면 InvalidArgument.
// - 디렉터리 구조 · 파일 목록 · 권한 · 심볼릭 링크 (Archive) 는 범위 밖이다 (별도 SDK 계획).
// - 해제 출력의 기본 제한은 ResourceLimits::forFiles() 를 쓰는 것이 좋다 (메모리 API 기본값은 출력 1 GiB 제한).
// 스레드 안전: 서로 다른 파일이면 동시에 불러도 된다.

#include <filesystem>
#include <functional>

#include <compressoryta/core/Allocator.hpp>
#include <compressoryta/core/Cancellation.hpp>
#include <compressoryta/core/Options.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

struct FileProgress {
    u64 bytesRead = 0;    // 지금까지 읽은 입력 바이트
    u64 totalInput = 0;   // 입력 파일 크기 (시작 시점)
    u64 bytesWritten = 0; // 지금까지 쓴 출력 바이트
};

struct FileOptions {
    bool overwrite = false;
    usize bufferSize = 256 * 1024; // 읽기 · 쓰기 버퍼 크기 (최소 4 KiB 로 올림)
    // 버퍼마다 불린다. false 를 돌려주면 취소 (Cancelled).
    std::function<bool(const FileProgress&)> onProgress;
    const CancellationToken* cancellation = nullptr; // 다른 스레드에서 취소
    Allocator allocator;
};

struct FileResult {
    CompressionFormat format = CompressionFormat::Store;
    u64 inputSize = 0;
    u64 outputSize = 0;
    u64 frameCount = 0; // 해제만: 해제한 프레임 수
    double seconds = 0.0;

    // 압축 파일 기준: 압축 = 압축 결과 / 원본, 해제 = 원본(출력) / 압축(입력). 0 으로 나누지 않는다
    [[nodiscard]] double sizeRatio() const noexcept {
        return inputSize == 0 ? 0.0 : static_cast<double>(outputSize) / static_cast<double>(inputSize);
    }
};

[[nodiscard]] COMPRESSORYTA_API Result<FileResult> compressFile(const std::filesystem::path& input,
                                                                const std::filesystem::path& output,
                                                                const CompressionOptions& options,
                                                                const FileOptions& fileOptions = {});

[[nodiscard]] COMPRESSORYTA_API Result<FileResult> decompressFile(const std::filesystem::path& input,
                                                                  const std::filesystem::path& output,
                                                                  const DecompressionOptions& options,
                                                                  const FileOptions& fileOptions = {});

} // namespace compressoryta

#pragma once
// 리소스 제한 — 외부에서 온 압축 데이터를 신뢰하지 않는다. docs/ResourceLimits.md
//
// 기본값은 메모리 API 에 안전한 값이다. 제한을 넘으면 ErrorCode::LimitExceeded.
// 헤더에 적힌 원본 크기는 검증 없이 할당에 쓰지 않는다: 자동 크기 출력은 실제로 만들어진 만큼만 키운다.

#include <compressoryta/core/Types.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

struct ResourceLimits {
    // 한 번의 압축 · 해제 호출 (또는 스트림 전체) 에 넣는 입력 바이트 상한
    u64 maxInputSize = kUnlimited;
    // 만들어 내는 출력 바이트 상한 (해제 결과 · 압축 결과 · 스트림 누적). 원본 크기를 모르는 스트림에도 적용된다.
    u64 maxOutputSize = 1 * kGiB;
    // codec 작업 메모리 (Allocator 를 거치는 할당의 동시 합계) 상한
    u64 maxMemoryUsage = 512 * kMiB;
    // Zstandard 해제 창 크기 상한 (2 의 거듭제곱으로 내림). LZ4 (최대 64 KiB) · DEFLATE (32 KiB) 는 형식상 고정.
    u64 maxWindowSize = 128 * kMiB;
    // 이어 붙은 프레임 (zstd · LZ4 Frame · gzip member) 수 상한
    u64 maxFrameCount = kUnlimited;
    // 해제 출력 / 소비한 입력 비율 상한 (zip bomb 방어). 0 = 끔.
    // 출력이 1 MiB 를 넘은 뒤부터 검사한다 (작은 입력의 정상적인 고압축률 오탐 방지).
    double maxCompressionRatio = 0.0;

    // 메모리 API 기본값 (위 값)
    [[nodiscard]] static ResourceLimits defaults() noexcept { return {}; }
    // 파일 API 에 맞춘 기본값: 출력 크기 무제한 (파일은 디스크로 흘려 보낸다), 메모리 · 창 제한은 유지
    [[nodiscard]] static ResourceLimits forFiles() noexcept {
        ResourceLimits l;
        l.maxOutputSize = kUnlimited;
        return l;
    }
    // 모든 제한 끔 (신뢰하는 데이터에만)
    [[nodiscard]] static ResourceLimits unlimited() noexcept {
        ResourceLimits l;
        l.maxInputSize = kUnlimited;
        l.maxOutputSize = kUnlimited;
        l.maxMemoryUsage = kUnlimited;
        l.maxWindowSize = kUnlimited;
        l.maxFrameCount = kUnlimited;
        l.maxCompressionRatio = 0.0;
        return l;
    }
};

} // namespace compressoryta

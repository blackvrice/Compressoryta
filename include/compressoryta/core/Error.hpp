#pragma once
// 명시적 오류 처리. 공개 함수는 예외를 던지지 않고 Result<T> 를 돌려준다.
//
//   auto packed = compressoryta::compress(bytes, compressoryta::CompressionOptions{});
//   if (!packed) { std::println("{}", packed.error().describe()); }
//
// ErrorCode 값은 C ABI (cmpr_status) 와 같은 숫자다 — 값을 바꾸거나 재사용하지 않고 끝에 추가만 한다.
// 스레드 안전: 값 타입.

#include <expected>
#include <string>
#include <string_view>

#include <compressoryta/core/Types.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

enum class ErrorCode : u32 {
    Unknown = 1,
    InvalidArgument = 2,      // 잘못된 인자 · 옵션 (수준 범위 밖, 겹치는 버퍼, 빈 경로 ...)
    UnsupportedFormat = 3,    // 이 빌드에 없는 형식 · 알 수 없는 형식 ID
    UnsupportedOperation = 4, // 형식은 있으나 그 동작이 안 됨 (LZ4 Block 스트리밍, Auto Profile ...)
    BufferTooSmall = 5,       // 사용자 출력 버퍼가 작다 (내용은 일부 쓰였을 수 있다)
    CorruptedData = 6,        // 손상 · 잘못된 헤더 · 기록된 크기와 실제 크기 불일치 · 뒤에 붙은 쓰레기
    TruncatedInput = 7,       // 입력이 프레임 중간에서 끝났다
    ChecksumMismatch = 8,     // 형식 자체 체크섬 또는 사용자가 기대한 체크섬 불일치
    LimitExceeded = 9,        // ResourceLimits 초과 (출력 크기 · 메모리 · 압축률 · 창 크기 · 프레임 수 · 입력 크기)
    OutOfMemory = 10,         // 메모리 할당 실패
    IoError = 11,             // 파일 읽기 · 쓰기 실패
    FileExists = 12,          // 출력 파일이 이미 있고 덮어쓰기를 허용하지 않았다
    NotFound = 13,            // 입력 파일 없음
    Cancelled = 14,           // 취소 요청 (CancellationToken · 진행률 콜백)
    InvalidState = 15,        // 스트림이 그 동작을 받을 상태가 아니다 (Finished 뒤 update, Error 뒤 사용 ...)
    InternalError = 16,       // 라이브러리 내부 오류 (버그) — 재현 정보를 보고해 주세요
};
inline constexpr ErrorCode kLastErrorCode = ErrorCode::InternalError;

[[nodiscard]] COMPRESSORYTA_API std::string_view errorCodeName(ErrorCode code) noexcept;

struct Error {
    ErrorCode code = ErrorCode::Unknown;
    std::string message; // 사람이 읽는 원인 (codec 이 준 원인 문자열 포함)

    // "<CodeName>: <message>"
    [[nodiscard]] std::string describe() const {
        std::string s(errorCodeName(code));
        if (!message.empty()) {
            s += ": ";
            s += message;
        }
        return s;
    }
};

// 명세의 이름 (CompressionError) 과 같은 타입
using CompressionError = Error;

template <class T>
using Result = std::expected<T, Error>;
using Status = Result<void>;

[[nodiscard]] inline std::unexpected<Error> makeError(ErrorCode code, std::string message = {}) {
    return std::unexpected<Error>(Error{code, std::move(message)});
}

} // namespace compressoryta

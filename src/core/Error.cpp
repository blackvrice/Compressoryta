#include <compressoryta/core/Error.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

std::string_view errorCodeName(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::Unknown: return "Unknown";
    case ErrorCode::InvalidArgument: return "InvalidArgument";
    case ErrorCode::UnsupportedFormat: return "UnsupportedFormat";
    case ErrorCode::UnsupportedOperation: return "UnsupportedOperation";
    case ErrorCode::BufferTooSmall: return "BufferTooSmall";
    case ErrorCode::CorruptedData: return "CorruptedData";
    case ErrorCode::TruncatedInput: return "TruncatedInput";
    case ErrorCode::ChecksumMismatch: return "ChecksumMismatch";
    case ErrorCode::LimitExceeded: return "LimitExceeded";
    case ErrorCode::OutOfMemory: return "OutOfMemory";
    case ErrorCode::IoError: return "IoError";
    case ErrorCode::FileExists: return "FileExists";
    case ErrorCode::NotFound: return "NotFound";
    case ErrorCode::Cancelled: return "Cancelled";
    case ErrorCode::InvalidState: return "InvalidState";
    case ErrorCode::InternalError: return "InternalError";
    }
    return "Unknown";
}

} // namespace compressoryta

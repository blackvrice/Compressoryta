#include <compressoryta/core/VersionInfo.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

VersionInfo libraryVersion() noexcept {
    return VersionInfo{COMPRESSORYTA_VERSION_MAJOR, COMPRESSORYTA_VERSION_MINOR, COMPRESSORYTA_VERSION_PATCH,
                       COMPRESSORYTA_VERSION_STRING,  COMPRESSORYTA_GIT_COMMIT,    COMPRESSORYTA_C_ABI_VERSION};
}

} // namespace compressoryta

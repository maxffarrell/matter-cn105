#include "ota_pq_manifest.hpp"

#include <mldsa_native.h>
#include <cstring>

namespace app::ota_pq {
namespace {
constexpr char kDirectDomain[] = "CN105-GH-OTA-v1";
constexpr char kDomain[] = "CN105-PQ-OTA-v1";
static_assert(sizeof(kDomain) + 12 + Digest{}.size() == kManifestSize);
static_assert(MLDSA87_PUBLICKEYBYTES == kPublicKeySize);
static_assert(MLDSA87_BYTES == kSignatureSize);

uint32_t uint32_le(const uint8_t *p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}
}

bool verify_release(const Trailer &trailer, const PublicKey &key, uint16_t vendor, uint16_t product,
                    std::string_view profile, Release &release) {
    constexpr size_t kMaxProfileSize = 64;
    const uint8_t *metadata = trailer.data() + sizeof(kDirectDomain);
    const uint32_t identity = uint32_t{vendor} | (uint32_t{product} << 16);
    static_assert(sizeof(kDirectDomain) == sizeof(kDomain));
    if (profile.empty() || profile.size() > kMaxProfileSize ||
        std::memcmp(trailer.data(), kDirectDomain, sizeof(kDirectDomain)) != 0 ||
        uint32_le(metadata) != identity) {
        return false;
    }
    std::array<uint8_t, kManifestSize + kMaxProfileSize> message;
    std::memcpy(message.data(), trailer.data(), kManifestSize);
    std::memcpy(message.data() + kManifestSize, profile.data(), profile.size());
    if (cn105_mldsa87_verify(trailer.data() + kManifestSize, message.data(),
                            kManifestSize + profile.size(), nullptr, 0, key.data()) != 0) {
        return false;
    }
    release.version = uint32_le(metadata + 4);
    release.image_size = uint32_le(metadata + 8);
    std::memcpy(release.digest.data(), metadata + 12, release.digest.size());
    return true;
}

bool verify(const Trailer &trailer, const Digest &digest, const PublicKey &key,
            uint16_t vendor, uint16_t product, uint32_t version, uint32_t image_size) {
    const uint8_t *metadata = trailer.data() + sizeof(kDomain);
    const uint32_t identity = uint32_t{vendor} | (uint32_t{product} << 16);
    if (std::memcmp(trailer.data(), kDomain, sizeof(kDomain)) != 0 ||
        uint32_le(metadata) != identity || uint32_le(metadata + 4) != version ||
        uint32_le(metadata + 8) != image_size ||
        std::memcmp(metadata + 12, digest.data(), digest.size()) != 0) {
        return false;
    }

    return cn105_mldsa87_verify(trailer.data() + kManifestSize, trailer.data(), kManifestSize,
                              nullptr, 0, key.data()) == 0;
}
}

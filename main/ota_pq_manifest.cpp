#include "ota_pq_manifest.hpp"

#include <mldsa_native.h>
#include <cstring>

namespace app::ota_pq {
namespace {
constexpr char kDomain[] = "CN105-PQ-OTA-v1";
static_assert(sizeof(kDomain) + 12 + Digest{}.size() == kManifestSize);
static_assert(MLDSA87_PUBLICKEYBYTES == kPublicKeySize);
static_assert(MLDSA87_BYTES == kSignatureSize);

uint32_t uint32_le(const uint8_t *p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}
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

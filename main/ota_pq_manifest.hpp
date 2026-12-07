#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace app::ota_pq {
inline constexpr std::size_t kManifestSize = 92;
inline constexpr std::size_t kSignatureSize = 4627;
inline constexpr std::size_t kPublicKeySize = 2592;
using Digest = std::array<uint8_t, 64>;
using Trailer = std::array<uint8_t, kManifestSize + kSignatureSize>;
using PublicKey = std::array<uint8_t, kPublicKeySize>;

bool verify(const Trailer &trailer, const Digest &digest, const PublicKey &key,
            uint16_t vendor, uint16_t product, uint32_t version, uint32_t image_size);
}

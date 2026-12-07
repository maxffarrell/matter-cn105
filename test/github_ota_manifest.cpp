#include "ota_pq_manifest.hpp"

#include <cstdlib>
#include <fstream>
#include <string>

template <typename Bytes>
Bytes read_exact(const char *path) {
    Bytes bytes{};
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) ||
        file.peek() != std::char_traits<char>::eof()) std::abort();
    return bytes;
}

// Run against a manifest produced by scripts/pq-ota.py package-github.
int main(int argc, char **argv) {
    using namespace app::ota_pq;
    if (argc != 8) return 2;
    const auto manifest = read_exact<Trailer>(argv[1]);
    const auto key = read_exact<PublicKey>(argv[2]);
    const std::string_view profile = argv[3];
    const auto version = std::stoul(argv[4]);
    const auto vendor = static_cast<uint16_t>(std::stoul(argv[5], nullptr, 0));
    const auto product = static_cast<uint16_t>(std::stoul(argv[6], nullptr, 0));
    const auto size = std::stoul(argv[7]);
    Release release{};
    if (!verify_release(manifest, key, vendor, product, profile, release) ||
        release.version != version || release.image_size != size) return 1;

    auto bad_signature = manifest;
    bad_signature.back() ^= 1;
    auto bad_digest = manifest;
    bad_digest[kManifestSize - 1] ^= 1;
    auto wrong_key = key;
    wrong_key[0] ^= 1;
    if (verify_release(bad_signature, key, vendor, product, profile, release) ||
        verify_release(bad_digest, key, vendor, product, profile, release) ||
        verify_release(manifest, wrong_key, vendor, product, profile, release) ||
        verify_release(manifest, key, vendor, product ^ 1, profile, release) ||
        verify_release(manifest, key, vendor ^ 1, product, profile, release) ||
        verify_release(manifest, key, vendor, product, "wrong-profile", release)) return 1;
}

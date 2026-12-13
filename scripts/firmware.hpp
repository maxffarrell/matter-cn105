#pragma once

#include <openssl/evp.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fw {
namespace fs = std::filesystem;
using Bytes = std::string;
using View = std::string_view;

inline void require(bool ok, const std::string &message) {
    if (!ok) throw std::runtime_error(message);
}

inline Bytes read(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    require(stream.good(), "Cannot open " + path.string());
    const auto length = stream.tellg();
    require(length >= 0, "Cannot determine file size");
    Bytes bytes(static_cast<size_t>(length), 0);
    stream.seekg(0);
    require(bool(stream.read(bytes.data(), length)), "Cannot read " + path.string());
    return bytes;
}

inline void write(const fs::path &path, View bytes) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(bytes.data(), bytes.size());
    stream.close();
    require(stream.good(), "Cannot write " + path.string());
}

inline uint32_t number(const std::string &value) {
    size_t n = 0;
    auto result = std::stoull(value, &n, 0);
    require(n == value.size() && result <= UINT32_MAX, "Invalid number: " + value);
    return static_cast<uint32_t>(result);
}

inline uint32_t get(View bytes, size_t offset, unsigned width = 4) {
    require(width <= 4 && offset <= bytes.size() && width <= bytes.size() - offset, "Truncated field");
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= uint32_t(static_cast<unsigned char>(bytes[offset+i])) << (8*i);
    return value;
}

inline Bytes le(uint64_t value, unsigned width) {
    Bytes result;
    while (width--) {
        result.push_back(static_cast<char>(value & 255));
        value >>= 8;
    }
    require(value == 0, "Integer field overflow");
    return result;
}

inline Bytes digest(View bytes, const EVP_MD *algorithm = EVP_sha256()) {
    unsigned size = 0;
    unsigned char result[EVP_MAX_MD_SIZE];
    require(EVP_Digest(bytes.data(), bytes.size(), result, &size, algorithm, nullptr) == 1, "Digest failed");
    return Bytes(reinterpret_cast<char *>(result), size);
}

inline Bytes hex(View bytes) {
    constexpr char digits[] = "0123456789abcdef";
    Bytes result;
    for (unsigned char byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

inline void check_image(View image) {
    require(image.size() >= 256 && get(image, 0, 1) == 0xe9 && image[23] == 1 &&
            digest(image.substr(0, image.size()-32)) == image.substr(image.size()-32),
            "Invalid ESP application or appended SHA-256");
}

struct Target { const char *name; uint32_t offset; };
inline Target target_for(uint32_t chip) {
    static const std::map<uint32_t, Target> targets{
        {0, {"esp32", 0x1000}}, {5, {"esp32c3", 0}}, {9, {"esp32s3", 0}},
        {12, {"esp32c2", 0}}, {13, {"esp32c6", 0}}, {16, {"esp32h2", 0}},
        {20, {"esp32c61", 0}}, {23, {"esp32c5", 0x2000}}
    };
    require(targets.count(chip), "Unsupported recovery target");
    return targets.at(chip);
}

inline Target check_bootloader(View boot, uint32_t chip, View boot_config, View app_config) {
    const auto target = target_for(chip);
    check_image(boot);
    require(get(boot,12,2) == chip && boot.size() <= 0x8000 - target.offset,
            "Wrong bootloader chip or bootloader overlaps partition table");
    std::ostringstream offset;
    offset << "0x" << std::hex << target.offset;
    auto check_config = [&](View config, const char *path) {
        auto expect = [&](Bytes key, Bytes value) {
            require(config.find("#define CONFIG_" + key + " " + value + "\n") != Bytes::npos,
                    Bytes(path) + ": unexpected " + key);
        };
        expect("IDF_TARGET", Bytes("\"") + target.name + "\"");
        expect("BOOTLOADER_OFFSET_IN_FLASH", offset.str());
        expect("PARTITION_TABLE_OFFSET", "0x8000");
        expect("BOOTLOADER_APP_ROLLBACK_ENABLE", "1");
    };
    check_config(boot_config, "bootloader");
    check_config(app_config, "application");
    return target;
}

struct Slot { uint32_t offset = 0, size = 0; };
struct Layout {
    std::array<Slot, 2> apps{};
    Slot metadata;
    uint32_t capacity() const { return std::min(apps[0].size, apps[1].size); }
};

// Partition records and their trailing MD5 record use ESP-IDF's binary layout.
inline Layout layout(View table, size_t flash_size = 4u << 20) {
    Layout result;
    std::map<Bytes, Slot> parts;
    bool checksum = false;
    for (size_t i = 0; i + 32 <= table.size(); i += 32) {
        const auto entry = table.substr(i, 32);
        const auto magic = get(entry, 0, 2);
        if (magic == 0xebeb) {
            require(digest(table.substr(0, i), EVP_md5()) == entry.substr(16), "Bad partition table digest");
            require(table.substr(i+32).find_first_not_of(char(0xff)) == View::npos, "Trailing partition data");
            checksum = true;
            break;
        }
        require(magic == 0x50aa, "Invalid partition table");
        const unsigned type = get(entry, 2, 1), subtype = get(entry, 3, 1);
        const Slot slot{get(entry, 4), get(entry, 8)};
        require(slot.offset >= 0x9000 && slot.offset % 4096 == 0 && slot.size &&
                uint64_t(slot.offset) + slot.size <= flash_size, "Invalid partition bounds");
        const auto label = entry.substr(12,16);
        const Bytes name(label.substr(0,label.find('\0')));
        for (const auto &part : parts) {
            const Slot &other = part.second;
            require(slot.offset >= other.offset + other.size || slot.offset + slot.size <= other.offset,
                    "Overlapping partitions");
        }
        require(!name.empty() && parts.emplace(name, slot).second, "Invalid partition name");
        if (type == 0) {
            require((subtype == 16 || subtype == 17) && slot.offset % 65536 == 0 &&
                    !result.apps.at(subtype-16).size, "Invalid OTA app layout");
            result.apps.at(subtype-16) = slot;
        } else if (type == 1 && subtype == 0) {
            require(!result.metadata.size && slot.size == 8192, "Invalid OTA metadata partition");
            result.metadata = slot;
        }
    }
    require(checksum && result.capacity() && result.metadata.size, "Missing table checksum, OTA slots or metadata");
    return result;
}

// ESP-IDF uses a CRC-32 seed of UINT32_MAX over the four sequence bytes.
inline uint32_t sequence_crc(View sequence) {
    uint32_t crc = 0;
    for (unsigned char byte : sequence) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

inline std::array<uint32_t, 2> sequences(View data, uint32_t first, uint32_t second) {
    std::array<uint32_t, 2> seq{};
    for (unsigned i : {0,1}) {
        const auto row = data.substr(4096*i, 32);
        seq[i] = get(row, 0);
        require(seq[i] && seq[i] != UINT32_MAX && sequence_crc(row.substr(0,4)) == get(row,28),
                "Invalid OTA sequence or CRC");
        require(get(row,24) == (i ? second : first), "Unexpected OTA slot state");
    }
    require(seq[0] % 2 != seq[1] % 2, "Both records select the same slot");
    return seq;
}

inline void check_recovery(View flash, View bootloader, View active, View fallback) {
    require(flash.size() == (4u << 20) || flash.size() == (8u << 20), "Expected full flash reads");
    check_image(bootloader);
    const auto chip = get(bootloader,12,2);
    const auto target = target_for(chip);
    require(bootloader.size() <= 0x8000 - target.offset &&
            flash.substr(target.offset,bootloader.size()) == bootloader, "Bootloader differs from reference");
    const auto parts = layout(flash.substr(0x8000,4096),flash.size());
    const auto seq = sequences(flash.substr(parts.metadata.offset,8192),2,2);
    unsigned index = (std::max(seq[0],seq[1])-1)%2;
    for (auto image : {active, fallback}) {
        check_image(image);
        require(get(image,12,2) == chip, "Recovery image targets a different chip");
        const auto slot = parts.apps[index];
        require(image.size() <= slot.size && flash.substr(slot.offset,image.size()) == image,
                "Slot differs from trusted reference");
        std::cout << "Verified ota_" << index << " SHA256 " << hex(digest(image)) << '\n';
        index ^= 1;
    }
}

// Matter OTA file header. Use the shortest unsigned TLV width for each field.
inline Bytes matter_image(View payload, uint32_t vendor, uint32_t product, uint32_t version, View label) {
    auto field = [](char tag, uint32_t value) {
        const unsigned size = value <= 255 ? 1 : value <= 65535 ? 2 : 4;
        return Bytes{char(size == 1 ? 0x24 : size == 2 ? 0x25 : 0x26),tag} + le(value,size);
    };
    require(!label.empty() && label.size() <= 64 && vendor <= 65535 && product <= 65535 &&
            payload.size() <= UINT32_MAX, "Invalid Matter OTA fields");
    const Bytes tlv = "\x15" + field(0,vendor) + field(1,product) + field(2,version)
        + "\x2c\x03" + le(label.size(),1) + Bytes(label) + field(4,payload.size())
        + field(8,1) + "\x30\x09\x20" + digest(payload) + "\x18";
    return le(0x1beef11e,4) + le(16+tlv.size()+payload.size(),8) + le(tlv.size(),4) + tlv + Bytes(payload);
}
} // namespace fw

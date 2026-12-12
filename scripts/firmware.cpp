#include "firmware.hpp"

using namespace fw;

namespace {
Layout built_layout(const fs::path &build) {
    return layout(read(build / "partition_table/partition-table.bin"));
}

struct Target { const char *name; uint32_t offset; };
Target check_bootloader(const fs::path &build, View boot, uint32_t chip) {
    static const std::map<uint32_t, Target> targets{
        {0, {"esp32", 0x1000}}, {5, {"esp32c3", 0}}, {9, {"esp32s3", 0}},
        {12, {"esp32c2", 0}}, {13, {"esp32c6", 0}}, {16, {"esp32h2", 0}},
        {20, {"esp32c61", 0}}, {23, {"esp32c5", 0x2000}}
    };
    require(targets.count(chip), "Unsupported recovery target");
    const auto target = targets.at(chip);
    check_image(boot);
    require(get(boot,12,2) == chip && boot.size() <= 0x8000 - target.offset,
            "Wrong bootloader chip or bootloader overlaps partition table");
    std::ostringstream offset;
    offset << "0x" << std::hex << target.offset;
    for (auto path : {"bootloader/config/sdkconfig.h", "config/sdkconfig.h"}) {
        const auto config = read(build/path);
        auto expect = [&](Bytes key, Bytes value) {
            require(config.find("#define CONFIG_" + key + " " + value + "\n") != Bytes::npos,
                    Bytes(path) + ": unexpected " + key);
        };
        expect("IDF_TARGET", Bytes("\"") + target.name + "\"");
        expect("BOOTLOADER_OFFSET_IN_FLASH", offset.str());
        expect("PARTITION_TABLE_OFFSET", "0x8000");
        expect("BOOTLOADER_APP_ROLLBACK_ENABLE", "1");
    }
    return target;
}

void bench(const fs::path &build, const std::string &mode) {
    const auto parts = built_layout(build);
    const auto app = read(build / "matter_cn105.bin");
    const auto boot = read(build / "bootloader/bootloader.bin");
    check_image(app);
    require(app.size() <= parts.capacity(), "App must fit both OTA slots");
    const auto target = check_bootloader(build,boot,get(app,12,2));
    Bytes flash(4 << 20,char(0xff));
    flash.replace(target.offset,boot.size(),boot);
    const auto table = read(build/"partition_table/partition-table.bin");
    require(table.size() <= 4096, "Invalid partition table length");
    flash.replace(0x8000,table.size(),table);
    for (unsigned i : {0,1}) {
        flash.replace(parts.apps[i].offset,app.size(),app);
        const Bytes sequence = le(3-i,4);
        const Bytes row = sequence + Bytes(20,0) + le(i ? 2 : 0,4) + le(sequence_crc(sequence),4);
        flash.replace(parts.metadata.offset + i*4096,32,row);
    }
    if (mode == "damaged") flash.at(parts.apps[1].offset) ^= 1;
    write("flash.bin",flash);
    std::cout << target.name << " " << parts.metadata.offset << " 0x" << std::hex << parts.apps[0].offset
              << " 0x" << parts.apps[1].offset << '\n';
}

void verify_board(const fs::path &build, uint32_t chip, uint32_t pid, uint32_t version, View label) {
    const Bytes app = read(build/"matter_cn105.bin");
    check_image(app);
    const auto app_version = View(app).substr(48,32);
    require(get(app,12,2) == chip && get(app,32) == 0xabcd5432 &&
            app_version.substr(0,app_version.find('\0')) == label,
            "Unexpected chip or application version");
    const auto capacity = built_layout(build).capacity();
    // The standalone UART-less transfer fixture has a separate test PID.
    if (pid == 0x8000) check_bootloader(build,read(build/"bootloader/bootloader.bin"),chip);
    require(app.size() <= capacity, "App must fit both OTA slots");
    const Bytes ota = read(build/"matter_cn105.ota");
    require(ota == matter_image(app,0xfff1,pid,version,label), "Matter OTA identity, version or payload mismatch");
    const auto hash = digest(ota);
    unsigned char base64[45]{};
    EVP_EncodeBlock(base64,reinterpret_cast<const unsigned char *>(hash.data()),hash.size());
    std::cout << "\"appSize\":" << app.size() << ",\"slotHeadroom\":" << capacity-app.size()
              << ",\"otaFileSize\":" << ota.size() << ",\"sha256\":\"" << hex(hash)
              << "\",\"sha256Base64\":\"" << base64 << "\"";
}

void check_key(View der) {
    const Bytes prefix = "\x30\x82\x0a\x32\x30\x0b\x06\x09\x60\x86\x48\x01\x65\x03\x04\x03\x13\x03\x82\x0a\x21";
    require(der.size() == 2592 + prefix.size()+1 && der.substr(0,prefix.size()) == prefix &&
            der[prefix.size()] == 0, "Expected an ML-DSA-87 public key");
}

// OpenSSL signs the manifest plus the profile. Only the manifest and
// signature travel on the wire. The device supplies its own profile.
void manifest(View image, uint32_t vendor, uint32_t product, uint32_t version, View profile) {
    check_image(image);
    const Bytes domain = profile.empty() ? "CN105-PQ-OTA-v1" : "CN105-GH-OTA-v1";
    const Bytes header = domain + '\0' + le(vendor,2) + le(product,2) + le(version,4)
        + le(image.size(),4) + digest(image,EVP_sha512());
    require(header.size()==92 && profile.size()<=64, "Invalid manifest");
    write("header",header);
    write("message",header + Bytes(profile));
}
} // namespace

int main(int argc, char **argv) try {
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "create" && argc == 8) {
        write(argv[7],matter_image(read(argv[6]),number(argv[2]),number(argv[3]),number(argv[4]),argv[5]));
    } else if (cmd == "verify" && argc == 7) {
        verify_board(argv[2],number(argv[3]),number(argv[4]),number(argv[5]),argv[6]);
    } else if (cmd == "check-recovery" && argc == 7) {
        require(!fs::equivalent(argv[2],argv[3]), "Supply independent flash reads");
        const auto flash = read(argv[2]);
        require(flash == read(argv[3]), "Flash reads differ");
        check_recovery(flash,read(argv[4]),read(argv[5]),read(argv[6]));
    } else if (cmd == "trial" && argc == 4) {
        bench(argv[2],argv[3]);
    } else if (cmd == "slots" && argc == 4) {
        require(sequences(read(argv[2]),number(argv[3]),2) == std::array<uint32_t,2>{3,2},
                "Unexpected trial sequences");
    } else if (cmd == "key" && argc == 3) {
        auto der = read(argv[2]);
        check_key(der);
        write("raw",der.substr(der.size()-2592));
    } else if (cmd == "manifest" && argc == 8) {
        auto image = read(argv[2]);
        auto anchor = read(argv[7]);
        require(anchor.size()==2592 && image.find(anchor)!=Bytes::npos, "Missing trust anchor in image");
        manifest(image,number(argv[3]),number(argv[4]),number(argv[5]),argv[6]);
    } else if (cmd == "capacity" && argc == 4) {
        require(built_layout(argv[2]).capacity() >= fs::file_size(argv[3]), "Update exceeds OTA slot");
    } else throw std::runtime_error("Unknown firmware command or incorrect arguments");
    return 0;
} catch (const std::exception &error) {
    std::cerr << "Firmware: " << error.what() << '\n';
    return 1;
}

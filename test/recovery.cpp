#include "../scripts/firmware.hpp"

using namespace fw;

Bytes reference(char marker, unsigned chip = 0, size_t size = 512) {
    Bytes image(size,0);
    image[0] = char(0xe9);
    image.replace(12,2,le(chip,2));
    image[23] = 1;
    image[100] = marker;
    return image + digest(image);
}

void check_board_configs() {
    struct Board { unsigned chip; const char *name; const char *offset; };
    const Board boards[] = {
        {0,"esp32","0x1000"}, {12,"esp32c2","0x0"}, {5,"esp32c3","0x0"},
        {23,"esp32c5","0x2000"}, {13,"esp32c6","0x0"}, {20,"esp32c61","0x0"},
        {16,"esp32h2","0x0"}, {9,"esp32s3","0x0"}
    };
    for (auto board : boards) {
        const Bytes config = Bytes("#define CONFIG_IDF_TARGET \"") + board.name + "\"\n" +
            "#define CONFIG_BOOTLOADER_OFFSET_IN_FLASH " + board.offset + "\n" +
            "#define CONFIG_PARTITION_TABLE_OFFSET 0x8000\n";
        const auto enabled = config + "#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1\n";
        const auto boot = reference(0,board.chip);
        const auto target = check_bootloader(boot,board.chip,enabled,enabled);
        require(target.offset == number(board.offset), "Wrong synthetic boot address");
        auto reject = [&](View image, View loader, View app) {
            try {
                check_bootloader(image,board.chip,loader,app);
                throw std::logic_error("Accepted invalid rollback configuration");
            } catch (const std::runtime_error &) {}
        };
        reject(boot,config,enabled);
        reject(boot,enabled,config);
        reject(reference(0,board.chip ^ 1),enabled,enabled);
        reject(reference(0,board.chip,0x8000-target.offset),enabled,enabled);
        auto wrong = enabled;
        wrong.replace(wrong.find(board.offset),strlen(board.offset),"0x3000");
        reject(boot,wrong,enabled);
    }
}

Bytes partition(char type, char subtype, unsigned offset, unsigned size, Bytes label) {
    label.resize(16);
    return le(0x50aa,2) + type + subtype + le(offset,4) + le(size,4) + label + le(0,4);
}

void record(Bytes &flash, size_t offset, uint32_t seq) {
    Bytes n = le(seq,4);
    flash.replace(offset,32,n + Bytes(20,0) + le(2,4) + le(sequence_crc(n),4));
}

int main() try {
    check_board_configs();
    const auto boot = reference(0,5), first = reference(1,5), second = reference(2,5);
    Bytes flash(4 << 20,char(0xff));
    Bytes table = partition(1,0,0x15000,8192,"otadata") + partition(0,16,0x20000,0x1e0000,"ota_0")
                + partition(0,17,0x200000,0x1e0000,"ota_1");
    table += le(0xebeb,2) + Bytes(14,char(0xff)) + digest(table,EVP_md5());
    flash.replace(0,boot.size(),boot);
    flash.replace(0x8000,table.size(),table);
    flash.replace(0x20000,first.size(),first);
    flash.replace(0x200000,second.size(),second);
    record(flash,0x15000,3);
    record(flash,0x16000,2);
    check_recovery(flash,boot,first,second);
    for (size_t offset : {8,0x8004,0x15018,0x1601c,0x20001,0x200100}) {
        Bytes damaged = flash;
        damaged[offset] ^= 1;
        try {
            check_recovery(damaged,boot,first,second);
            throw std::logic_error("Accepted damaged flash");
        } catch (const std::runtime_error &) {}
    }
    for (unsigned chip : {0,23}) {
        Bytes wide(8 << 20,char(0xff));
        auto wide_table = partition(1,0,0x15000,8192,"otadata") + partition(0,16,0x20000,0x3e0000,"ota_0")
                        + partition(0,17,0x400000,0x3e0000,"ota_1");
        wide_table += le(0xebeb,2) + Bytes(14,char(0xff)) + digest(wide_table,EVP_md5());
        try {
            layout(wide_table);
            throw std::logic_error("Accepted 8 MiB layout on 4 MiB flash");
        } catch (const std::runtime_error &) {}
        const auto loader = reference(0,chip), app = reference(1,chip);
        wide.replace(target_for(chip).offset,loader.size(),loader);
        wide.replace(0x8000,wide_table.size(),wide_table);
        wide.replace(0x20000,app.size(),app);
        wide.replace(0x400000,app.size(),app);
        record(wide,0x15000,3);
        record(wide,0x16000,2);
        check_recovery(wide,loader,app,app);
        wide.replace(0x400000,first.size(),first);
        try {
            check_recovery(wide,loader,app,first);
            throw std::logic_error("Accepted cross-chip fallback");
        } catch (const std::runtime_error &) {}
    }
    record(flash,0x16000,4);
    check_recovery(flash,boot,second,first);

    // Independent known header for a three-byte Matter payload, including SHA-256.
    require(hex(matter_image("abc",0xfff1,0x8000,2002,"0.2.2")) ==
        "1ef1ee1b52000000000000003f000000152500f1ff250100802502d2072c0305302e322e32240403"
        "240801300920ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad18616263",
        "Matter OTA wire format changed");
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}

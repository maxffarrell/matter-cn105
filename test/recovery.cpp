#include "../scripts/firmware.hpp"

using namespace fw;

Bytes reference(char marker) {
    Bytes image(512,0);
    image[0] = char(0xe9);
    image[23] = 1;
    image[100] = marker;
    return image + digest(image);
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
    const auto boot = reference(0), first = reference(1), second = reference(2);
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

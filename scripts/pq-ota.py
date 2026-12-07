"""Export an ML-DSA-87 trust anchor or sign a full-image CN105 Matter OTA."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
DOMAIN = b"CN105-PQ-OTA-v1\x00"
PUBLIC_KEY_DER_PREFIX = bytes.fromhex("30820a32300b060960864801650304031303820a2100")
ML_DSA_87_PUBLIC_KEY_SIZE = 2592
ML_DSA_87_SIGNATURE_SIZE = 4627


def public_key(openssl, key_file, public_input=False, passin=None):
    pubin = ["-pubin"] if public_input else []
    password = ["-passin", passin] if passin else []
    der = subprocess.check_output(
        [openssl, "pkey", *pubin, *password, "-in", str(key_file), "-pubout", "-outform", "DER"]
    )
    if (
        not der.startswith(PUBLIC_KEY_DER_PREFIX)
        or len(der) != len(PUBLIC_KEY_DER_PREFIX) + ML_DSA_87_PUBLIC_KEY_SIZE
    ):
        raise ValueError("Expected an ML-DSA-87 key.")
    return der, der[len(PUBLIC_KEY_DER_PREFIX):]


def build_value(text, pattern, name):
    match = re.search(pattern, text, re.MULTILINE)
    if not match:
        raise ValueError(f"Could not determine {name} from the firmware build.")
    return match[1]


def package(args):
    build = args.build_dir.resolve()
    cache = (build / "CMakeCache.txt").read_text()
    config = (build / "config/sdkconfig.h").read_text()
    key_path = build_value(cache, r"^MATTER_CN105_OTA_PQ_PUBLIC_KEY:FILEPATH=(.+)$", "the trust anchor")
    version = build_value(cache, r"^PROJECT_VER:STRING=(.+)$", "the software version")
    number = int(build_value(cache, r"^PROJECT_VER_NUMBER:STRING=(\d+)$", "the software version number"))
    vendor = int(build_value(config, r"^#define CONFIG_DEVICE_VENDOR_ID (0x[0-9A-Fa-f]+)$", "the vendor ID"), 16)
    product = int(build_value(config, r"^#define CONFIG_DEVICE_PRODUCT_ID (0x[0-9A-Fa-f]+)$", "the product ID"), 16)
    if re.search(r"^#define CONFIG_APP_PROJECT_VER_FROM_CONFIG 1$", config, re.MULTILINE):
        raise ValueError("PQ OTA packaging requires the version set in CMake.")

    der, raw_key = public_key(args.openssl, args.signing_key, passin=args.passin)
    image = (build / "matter_cn105.bin").read_bytes()
    if Path(key_path).read_bytes() != raw_key or raw_key not in image:
        raise ValueError("The signing key does not match the PQ trust anchor embedded in this firmware.")

    manifest = DOMAIN + struct.pack("<HHII", vendor, product, number, len(image)) + hashlib.sha512(image).digest()
    with TemporaryDirectory(prefix="cn105-pq-ota-") as work_dir:
        work = Path(work_dir)
        manifest_file = work / "manifest"
        signature_file = work / "signature"
        public_file = work / "public.der"
        payload_file = work / "payload"
        ota_file = work / "image.ota"
        manifest_file.write_bytes(manifest)
        public_file.write_bytes(der)
        subprocess.run(
            [args.openssl, "pkeyutl", "-sign", "-rawin", "-inkey", str(args.signing_key),
             *(["-passin", args.passin] if args.passin else []),
             "-in", str(manifest_file), "-out", str(signature_file)],
            check=True,
        )
        subprocess.run(
            [args.openssl, "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
             "-inkey", str(public_file), "-sigfile", str(signature_file), "-in", str(manifest_file)],
            check=True,
        )
        signature = signature_file.read_bytes()
        if len(signature) != ML_DSA_87_SIGNATURE_SIZE:
            raise ValueError("Unexpected ML-DSA-87 signature size.")

        payload = image + manifest + signature
        part_tool = Path(os.environ["IDF_PATH"]) / "components/partition_table/gen_esp32part.py"
        table = subprocess.check_output(
            [sys.executable, str(part_tool), str(build / "partition_table/partition-table.bin")], text=True
        )
        slots = {}
        for line in table.splitlines():
            fields = [field.strip() for field in line.split(",")]
            if len(fields) > 4 and fields[1] == "app" and fields[2] in {"ota_0", "ota_1"}:
                size = fields[4]
                slots[fields[2]] = int(size[:-1], 0) * 1024 if size.endswith("K") else int(size, 0)
        if slots.keys() != {"ota_0", "ota_1"} or len(payload) > min(slots.values()):
            raise ValueError("The signed payload must fit both OTA partitions in the built layout.")
        payload_file.write_bytes(payload)

        ota_tool = (
            ROOT / "managed_components/espressif__esp_matter/connectedhomeip/connectedhomeip"
            / "src/app/ota_image_tool.py"
        )
        subprocess.run(
            [sys.executable, str(ota_tool), "create", "-v", str(vendor), "-p", str(product),
             "-vn", str(number), "-vs", version, "-da", "sha256", str(payload_file), str(ota_file)],
            check=True,
        )
        with args.output.open("xb") as result:
            result.write(ota_file.read_bytes())
    print(f"Packaged {version} ({number}) with ML-DSA-87 OTA authorization in {args.output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl", help="OpenSSL with ML-DSA-87 support")
    actions = parser.add_subparsers(dest="command", required=True)
    export = actions.add_parser("public-key", help="Convert a public PEM to the raw firmware trust anchor")
    export.add_argument("public_pem", type=Path)
    export.add_argument("output", type=Path)
    sign = actions.add_parser("package", help="Sign an opt-in build with its matching release key")
    sign.add_argument("build_dir", type=Path)
    sign.add_argument("signing_key", type=Path)
    sign.add_argument("output", type=Path)
    sign.add_argument("--passin", help="OpenSSL password source, such as env:CN105_SIGNER_PASSWORD")
    args = parser.parse_args()
    try:
        if args.command == "public-key":
            _, raw = public_key(args.openssl, args.public_pem, public_input=True)
            with args.output.open("xb") as result:
                result.write(raw)
        else:
            package(args)
    except (KeyError, OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"PQ OTA: {error}\n")


if __name__ == "__main__":
    main()

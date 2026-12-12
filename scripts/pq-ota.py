"""Export an ML-DSA-87 trust anchor or sign a CN105 OTA release."""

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
GITHUB_DOMAIN = b"CN105-GH-OTA-v1\x00"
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


def check_slots(build, payload_size):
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
    if slots.keys() != {"ota_0", "ota_1"} or payload_size > min(slots.values()):
        raise ValueError("The payload must fit both OTA partitions in the built layout.")


def github_profile(cache, config):
    profile = build_value(cache, r"^MATTER_CN105_GITHUB_OTA_PROFILE:STRING=([a-z0-9][a-z0-9_-]{0,63})$",
                          "the GitHub OTA profile")
    if re.search(r"^MATTER_CN105_SETUP_FILE:FILEPATH=.+$", cache, re.MULTILINE):
        raise ValueError("Public OTA assets cannot contain private Matter commissioning data.")
    if re.search(r"^MATTER_CN105_(?:DEVICE_NAME|NODE_LABEL):STRING=.+$", cache, re.MULTILINE):
        raise ValueError("Public OTA assets cannot contain a device-specific node label.")
    private_wifi = r'^#define CONFIG_DEFAULT_WIFI_(?:SSID|PASSWORD) "(?:[^"\\]|\\.)+"$'
    if re.search(private_wifi, config, re.MULTILINE):
        raise ValueError("Public OTA assets cannot contain preset Wi-Fi credentials.")
    return profile


def package(args):
    build = args.build_dir.resolve()
    cache = (build / "CMakeCache.txt").read_text()
    config = (build / "config/sdkconfig.h").read_text()
    key_path = build_value(cache, r"^MATTER_CN105_OTA_PQ_PUBLIC_KEY:FILEPATH=(.+)$", "the trust anchor")
    version = build_value(cache, r"^(?:CN105_BUILD_VERSION:INTERNAL|PROJECT_VER:STRING)=(.+)$", "the software version")
    number = int(build_value(cache, r"^(?:CN105_BUILD_NUMBER:INTERNAL|PROJECT_VER_NUMBER:STRING)=(\d+)$", "the software version number"))
    vendor = int(build_value(config, r"^#define CONFIG_DEVICE_VENDOR_ID (0x[0-9A-Fa-f]+)$", "the vendor ID"), 16)
    product = int(build_value(config, r"^#define CONFIG_DEVICE_PRODUCT_ID (0x[0-9A-Fa-f]+)$", "the product ID"), 16)
    if re.search(r"^#define CONFIG_APP_PROJECT_VER_FROM_CONFIG 1$", config, re.MULTILINE):
        raise ValueError("PQ OTA packaging requires the version set in CMake.")

    direct = args.command == "package-github"
    web = args.command == "package-web"
    profile = github_profile(cache, config) if direct else "esp32c3-web" if web else None
    der, raw_key = public_key(args.openssl, args.signing_key, passin=args.passin)
    image = (build / "matter_cn105.bin").read_bytes()
    build_anchor = Path(key_path).read_bytes()
    if len(build_anchor) != ML_DSA_87_PUBLIC_KEY_SIZE or build_anchor not in image:
        raise ValueError("The configured OTA trust anchor is absent from the firmware.")
    migration_anchor = getattr(args, "migration_anchor", None)
    if migration_anchor:
        build_value(cache, r"^MATTER_CN105_GITHUB_OTA_PROFILE:STRING=(.+)$", "the destination OTA profile")
        expected_key = migration_anchor.read_bytes()
    else:
        expected_key = build_anchor
    if expected_key != raw_key:
        raise ValueError("The signing key does not match the expected OTA trust anchor.")

    domain = GITHUB_DOMAIN if profile else DOMAIN
    manifest = domain + struct.pack("<HHII", vendor, product, number, len(image)) + hashlib.sha512(image).digest()
    message = manifest + profile.encode("ascii") if profile else manifest
    check_slots(build, len(image) if profile else len(image) + len(manifest) + ML_DSA_87_SIGNATURE_SIZE)
    with TemporaryDirectory(prefix="cn105-pq-ota-") as work_dir:
        work = Path(work_dir)
        manifest_file = work / "manifest"
        signature_file = work / "signature"
        public_file = work / "public.der"
        payload_file = work / "payload"
        ota_file = work / "image.ota"
        manifest_file.write_bytes(message)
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

        if direct:
            args.output.mkdir()
            (args.output / f"{profile}.bin").write_bytes(image)
            (args.output / f"{profile}.manifest").write_bytes(manifest + signature)
            print(f"Packaged GitHub OTA profile {profile}, version {version} ({number}), in {args.output}")
            return

        if web:
            with args.output.open("xb") as result:
                result.write(manifest + signature + image)
            print(f"Packaged signed web OTA version {version} ({number}) in {args.output}")
            return

        payload = image + manifest + signature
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


def verify_github(args):
    profile = args.profile
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,63}", profile):
        raise ValueError("Invalid GitHub OTA profile.")
    image = (args.assets / f"{profile}.bin").read_bytes()
    trailer = (args.assets / f"{profile}.manifest").read_bytes()
    manifest_size = len(GITHUB_DOMAIN) + struct.calcsize("<HHII") + hashlib.sha512().digest_size
    expected = GITHUB_DOMAIN + struct.pack("<HHII", args.vendor, args.product, args.version, len(image))
    expected += hashlib.sha512(image).digest()
    if len(trailer) != manifest_size + ML_DSA_87_SIGNATURE_SIZE or trailer[:manifest_size] != expected:
        raise ValueError("GitHub OTA assets do not match the expected version, identity or image digest.")
    der, raw_key = public_key(args.openssl, args.public_key, public_input=True)
    if raw_key not in image:
        raise ValueError("The published image does not embed the expected OTA trust anchor.")
    with TemporaryDirectory(prefix="cn105-pq-verify-") as work_dir:
        work = Path(work_dir)
        (work / "key").write_bytes(der)
        (work / "message").write_bytes(expected + profile.encode("ascii"))
        (work / "signature").write_bytes(trailer[manifest_size:])
        subprocess.run(
            [args.openssl, "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
             "-inkey", str(work / "key"), "-sigfile", str(work / "signature"),
             "-in", str(work / "message")],
            check=True,
        )
    print(f"Verified GitHub OTA {profile} ({args.version}), SHA-512 {hashlib.sha512(image).hexdigest()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl", help="OpenSSL with ML-DSA-87 support")
    actions = parser.add_subparsers(dest="command", required=True)
    export = actions.add_parser("public-key", help="Convert a public PEM to the raw firmware trust anchor")
    export.add_argument("public_pem", type=Path)
    export.add_argument("output", type=Path)
    for command, help_text in (
        ("package", "Sign a full-image Matter OTA package"),
        ("package-web", "Sign a package for the manual web OTA endpoint"),
        ("package-github", "Sign a pair of GitHub release assets into a new output directory"),
    ):
        sign = actions.add_parser(command, help=help_text)
        sign.add_argument("build_dir", type=Path)
        sign.add_argument("signing_key", type=Path)
        sign.add_argument("output", type=Path)
        sign.add_argument("--passin", help="OpenSSL password source, such as env:CN105_SIGNER_PASSWORD")
        if command == "package":
            sign.add_argument("--migration-anchor", type=Path,
                              help="Raw trust anchor of the installed Matter firmware for an authorized migration")
    verify = actions.add_parser("verify-github", help="Verify a pair of GitHub OTA release assets")
    verify.add_argument("assets", type=Path)
    verify.add_argument("public_key", type=Path)
    verify.add_argument("profile")
    verify.add_argument("version", type=int)
    verify.add_argument("vendor", type=lambda value: int(value, 0))
    verify.add_argument("product", type=lambda value: int(value, 0))
    args = parser.parse_args()
    try:
        if args.command == "public-key":
            _, raw = public_key(args.openssl, args.public_pem, public_input=True)
            with args.output.open("xb") as result:
                result.write(raw)
        elif args.command == "verify-github":
            verify_github(args)
        else:
            package(args)
    except subprocess.CalledProcessError as error:
        parser.exit(1, f"PQ OTA: {Path(error.cmd[0]).name} exited with status {error.returncode}.\n")
    except (KeyError, OSError, ValueError, struct.error) as error:
        parser.exit(1, f"PQ OTA: {error}\n")


if __name__ == "__main__":
    main()

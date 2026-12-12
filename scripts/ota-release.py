"""Check board builds and package the isolated ESP32-C3 bench OTA image."""

import argparse
import base64
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
PROFILE = "esp32c3-wifi-bench"
BOARD_PROFILES = (
    "esp32-wifi", "esp32c2-wifi", "esp32c3-wifi", "esp32c61-wifi",
    "esp32s3-wifi", "esp32c5-dual", "esp32c6-dual", "esp32h2-thread",
)
VID = 0xFFF1
PID = 0x8001


def release_version():
    version = json.loads((ROOT / "package.json").read_text())["version"]
    components = re.fullmatch(r"(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})", version)
    if not components or version == "0.0.0":
        raise ValueError("Use a stable MAJOR.MINOR.PATCH version with each component at most 999.")
    major, minor, patch = map(int, components.groups())
    return version, major * 1_000_000 + minor * 1_000 + patch


def verify_build(build, version, software_version, profile=PROFILE):
    target, transport = profile.split("-")[:2]
    pid = PID if profile == PROFILE else 0x8000
    config = set((build / "config" / "sdkconfig.h").read_text().splitlines())
    expected_config = {
        f"CONFIG_IDF_TARGET_{target.upper()}": "1",
        "CONFIG_ENABLE_CHIPOBLE": "1",
        "CONFIG_DEVICE_VENDOR_ID": "0xFFF1",
        "CONFIG_DEVICE_PRODUCT_ID": f"0x{pid:04X}",
        "CONFIG_ENABLE_OTA_REQUESTOR": "1",
    }
    if profile == PROFILE or target not in ("esp32s3", "esp32c6"):
        expected_config.update(CONFIG_CN105_UART_RX_PIN="-1", CONFIG_CN105_UART_TX_PIN="-1")
    if transport in ("wifi", "dual"):
        expected_config.update(CONFIG_ENABLE_WIFI_STATION="1", CONFIG_WIFI_NETWORK_COMMISSIONING_DRIVER="1",
                               CONFIG_WIFI_NETWORK_ENDPOINT_ID="0")
    elif "#define CONFIG_WIFI_NETWORK_COMMISSIONING_DRIVER 1" in config:
        raise ValueError(f"Unexpected Wi-Fi driver for {profile}.")
    if transport in ("dual", "thread"):
        expected_config.update(
            CONFIG_ENABLE_MATTER_OVER_THREAD="1",
            CONFIG_THREAD_NETWORK_COMMISSIONING_DRIVER="1",
            CONFIG_THREAD_NETWORK_ENDPOINT_ID="3" if transport == "dual" else "0",
            CONFIG_OPENTHREAD_MTD="1",
            CONFIG_OPENTHREAD_SRP_CLIENT="1",
            CONFIG_OPENTHREAD_DNS_CLIENT="1",
        )
    elif "#define CONFIG_THREAD_NETWORK_COMMISSIONING_DRIVER 1" in config:
        raise ValueError(f"Unexpected Thread driver for {profile}.")
    if transport == "dual":
        expected_config.update(CONFIG_LWIP_IPV6_AUTOCONFIG="1", CONFIG_ESP_COEX_SW_COEXIST_ENABLE="1")
    with (build / "build.ninja").open() as ninja:
        versions = {match for line in ninja if "CHIP_CONFIG_SOFTWARE_VERSION_NUMBER" in line
                    for match in re.findall(r"-DCHIP_CONFIG_SOFTWARE_VERSION_NUMBER=(\d+)\b", line)}
    if versions != {str(software_version)}:
        raise ValueError("Matter software version does not match package.json.")
    for key, value in expected_config.items():
        if f"#define {key} {value}" not in config:
            raise ValueError(f"Unexpected {profile} configuration for {key}.")

    if transport in ("dual", "thread"):
        # Enabling both drivers in Kconfig alone can still leave the second
        # interface out of the application. Check live symbols after linking.
        required = {"GenericThreadDriver::Init("}
        if transport == "dual":
            required.update({"ESPWiFiDriver::Init(", "secondary_network_interface::create("})
        with (build / "matter_cn105.map").open() as link_map:
            for line in link_map:
                if re.match(r"^\s+0x0*[1-9a-f][0-9a-f]*\s+", line):
                    required = {symbol for symbol in required if symbol not in line}
                    if not required:
                        break
        if required:
            raise ValueError(f"Missing linked network symbols: {sorted(required)}")

    app = build / "matter_cn105.bin"
    image = build / "matter_cn105.ota"
    app_bytes = app.read_bytes()
    image_info = subprocess.check_output(
        [sys.executable, "-m", "esptool", "--chip", target, "image-info", str(app)], text=True
    )
    if (
        not re.search(rf"^App version: {re.escape(version)}\s*$", image_info, re.MULTILINE)
        or not re.search(r"^Validation hash: [0-9a-f]+ \(valid\)$", image_info, re.MULTILINE)
    ):
        raise ValueError(f"{target} app version or image hash did not validate.")

    idf = Path(json.loads((build / "project_description.json").read_text())["idf_path"])
    sys.path.insert(0, str(idf / "components/partition_table"))
    import gen_esp32part

    table = gen_esp32part.PartitionTable.from_binary((build / "partition_table/partition-table.bin").read_bytes())
    table.verify()
    slots = {p.name: p.size for p in table if p.type == 0 and p.subtype in (16, 17)}
    if slots.keys() != {"ota_0", "ota_1"} or len(app_bytes) > min(slots.values()):
        raise ValueError("Application must fit both OTA slots.")

    tool_path = (
        ROOT / "managed_components/espressif__esp_matter/connectedhomeip/connectedhomeip"
        / "src/app/ota_image_tool.py"
    )
    spec = importlib.util.spec_from_file_location("matter_ota_image_tool", tool_path)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    magic, total, header_size, header = tool.parse_header(SimpleNamespace(image_file=image))
    image_bytes = image.read_bytes()
    payload = image_bytes[struct.calcsize(tool.FIXED_HEADER_FORMAT) + header_size:]
    fields = tool.HeaderTag
    expected_header = {
        fields.VENDOR_ID: VID,
        fields.PRODUCT_ID: pid,
        fields.VERSION: software_version,
        fields.VERSION_STRING: version,
        fields.PAYLOAD_SIZE: len(app_bytes),
        fields.DIGEST_TYPE: tool.DIGEST_ALGORITHM_ID["sha256"],
        fields.DIGEST: hashlib.sha256(app_bytes).digest(),
    }
    if (
        magic != tool.HEADER_MAGIC
        or total != len(image_bytes)
        or payload != app_bytes
        or any(header.get(key) != value for key, value in expected_header.items())
    ):
        raise ValueError("Matter OTA header or payload did not match the expected image.")

    digest = hashlib.sha256(image_bytes).digest()
    return image_bytes, {
        "profile": profile,
        "vendorId": VID,
        "productId": pid,
        "softwareVersion": software_version,
        "softwareVersionString": version,
        "appSize": len(app_bytes),
        "slotHeadroom": min(slots.values()) - len(app_bytes),
        "otaFileSize": len(image_bytes),
        "sha256": digest.hex(),
        "sha256Base64": base64.b64encode(digest).decode("ascii"),
        "sourceCommit": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
    }


def build_package(version, software_version):
    with TemporaryDirectory(prefix="build-ota-bench-", dir=ROOT) as temp:
        build = Path(temp)
        subprocess.run(
            [
                "idf.py", "-B", str(build), "-D", "IDF_TARGET=esp32c3",
                "-D", f"SDKCONFIG={build / 'sdkconfig'}",
                "-D", "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.ota-bench",
                "-D", f"PROJECT_VER={version}", "-D", f"PROJECT_VER_NUMBER={software_version}",
                "build", "matter_ota",
            ],
            cwd=ROOT,
            check=True,
        )
        image, manifest = verify_build(build, version, software_version)

    output = ROOT / "build-release-artifacts"
    output.mkdir(exist_ok=True)
    filename = f"matter-cn105-{version}-{PROFILE}.ota"
    (output / filename).write_bytes(image)
    manifest["otaFile"] = filename
    (output / f"matter-cn105-{version}-{PROFILE}.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Verified {filename}: Matter SoftwareVersion {software_version}, SHA-256 {manifest['sha256']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--list-boards", action="store_true", help="Print the GitHub Actions matrix as JSON.")
    mode.add_argument("--print-version", action="store_true", help="Print the stable release version without building.")
    mode.add_argument("--print-software-version", action="store_true", help="Print the Matter software version number.")
    mode.add_argument("--print-build-version", action="store_true", help="Print the version pair as a CMake list.")
    mode.add_argument("--verify-board", choices=BOARD_PROFILES, help="Verify a default board build and its Matter OTA.")
    parser.add_argument("--build-dir", type=Path, help="ESP-IDF build directory for --verify-board.")
    args = parser.parse_args()
    if bool(args.verify_board) != bool(args.build_dir):
        parser.error("Use --verify-board and --build-dir together.")
    version, software_version = release_version()
    if args.list_boards:
        print(json.dumps(BOARD_PROFILES))
    elif args.verify_board:
        _, manifest = verify_build(args.build_dir.resolve(), version, software_version, args.verify_board)
        print(json.dumps(manifest, indent=2))
    elif args.print_build_version:
        print(f"{version};{software_version}")
    elif args.print_version:
        print(version)
    elif args.print_software_version:
        print(software_version)
    else:
        build_package(version, software_version)

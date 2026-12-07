"""Build and verify an isolated ESP32-C3 Matter OTA image for bench testing."""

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
VID = 0xFFF1
PID = 0x8001


def release_version():
    version = json.loads((ROOT / "package.json").read_text())["version"]
    components = re.fullmatch(r"(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})", version)
    if not components or version == "0.0.0":
        raise ValueError("Use a stable MAJOR.MINOR.PATCH version with each component at most 999.")
    major, minor, patch = map(int, components.groups())
    return version, major * 1_000_000 + minor * 1_000 + patch


def verify_build(build, version, software_version):
    config = (build / "config" / "sdkconfig.h").read_text()
    expected_config = {
        "CONFIG_IDF_TARGET_ESP32C3": "1",
        "CONFIG_DEVICE_VENDOR_ID": "0xFFF1",
        "CONFIG_DEVICE_PRODUCT_ID": "0x8001",
        "CONFIG_ENABLE_OTA_REQUESTOR": "1",
        "CONFIG_CN105_UART_RX_PIN": "-1",
        "CONFIG_CN105_UART_TX_PIN": "-1",
    }
    for key, value in expected_config.items():
        if f"#define {key} {value}" not in config.splitlines():
            raise ValueError(f"Unexpected bench configuration for {key}.")

    app = build / "matter_cn105.bin"
    image = build / "matter_cn105.ota"
    app_bytes = app.read_bytes()
    image_info = subprocess.check_output(
        [sys.executable, "-m", "esptool", "--chip", "esp32c3", "image-info", str(app)], text=True
    )
    if (
        not re.search(rf"^App version: {re.escape(version)}\s*$", image_info, re.MULTILINE)
        or not re.search(r"^Validation hash: [0-9a-f]+ \(valid\)$", image_info, re.MULTILINE)
    ):
        raise ValueError("ESP32-C3 app version or image hash did not validate.")

    partitions = (ROOT / "partitions.csv").read_text().splitlines()
    slots = {}
    for line in partitions:
        fields = [field.strip() for field in line.split(",")]
        if len(fields) > 4 and fields[1] == "app" and fields[2] in {"ota_0", "ota_1"}:
            slots[fields[2]] = int(fields[4], 0)
    if slots.keys() != {"ota_0", "ota_1"} or len(app_bytes) > min(slots.values()):
        raise ValueError("Application must fit both bench OTA slots.")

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
        fields.PRODUCT_ID: PID,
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
        raise ValueError("Matter OTA header or payload did not match the expected bench image.")

    digest = hashlib.sha256(image_bytes).digest()
    return image_bytes, {
        "profile": PROFILE,
        "vendorId": VID,
        "productId": PID,
        "softwareVersion": software_version,
        "softwareVersionString": version,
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
    mode.add_argument("--print-version", action="store_true", help="Print the stable release version without building.")
    mode.add_argument("--print-software-version", action="store_true", help="Print the Matter software version number.")
    args = parser.parse_args()
    version, software_version = release_version()
    if args.print_version:
        print(version)
    elif args.print_software_version:
        print(software_version)
    else:
        build_package(version, software_version)

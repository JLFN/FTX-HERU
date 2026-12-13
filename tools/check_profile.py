#!/usr/bin/env python3
"""Validate the HERU FTX device profile.

Runs three layers of checks:

1. JSON Schema validation when the jsonschema package is installed.
2. Cross-checks inside the profile: frame lengths, addresses, command numbers,
   field bounds, unique register addresses and MQTT references.
3. Cross-checks against the firmware sources: board pins, radio registers,
   firmware version and the Modbus holding register count.

Usage:
    python3 tools/check_profile.py
    python3 tools/check_profile.py --profile schema/heru-device.json

Exit code 0 means every check passed.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

TYPE_SIZE = {"int16": 2, "uint16": 2, "uint8": 1, "bool": 1}
SCHEMA_NOTE_PRINTED = False


def load_json(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as handle:
        return json.load(handle)


def parse_hex_frame(text: str) -> bytes:
    return bytes.fromhex(text)


def check_schema(instance_path: Path, schema_path: Path, label: str,
                 errors: list[str]) -> None:
    global SCHEMA_NOTE_PRINTED
    try:
        import jsonschema  # type: ignore
    except ImportError:
        if not SCHEMA_NOTE_PRINTED:
            print("note: jsonschema is not installed; skipped JSON Schema "
                  "checks (pip install jsonschema)", file=sys.stderr)
            SCHEMA_NOTE_PRINTED = True
        return

    schema = load_json(schema_path)
    try:
        jsonschema.Draft202012Validator.check_schema(schema)
    except jsonschema.SchemaError as exc:
        errors.append(f"{label} schema is invalid: {exc.message}")
        return

    instance = load_json(instance_path)
    validator = jsonschema.Draft202012Validator(schema)
    for error in sorted(validator.iter_errors(instance), key=lambda item: item.path):
        location = "/".join(str(part) for part in error.path) or "<root>"
        errors.append(f"{label} schema violation at {location}: {error.message}")


def read_board(profile: dict, errors: list[str]) -> None:
    board = (ROOT / "include" / "board.h").read_text(encoding="utf-8")

    pins = {}
    for match in re.finditer(r"#define\s+PIN_NRF905_([A-Z]+)\s+(\d+)", board):
        pins[match.group(1).lower()] = int(match.group(2))

    expected_pins = profile["radio"]["pins"]
    for name, value in expected_pins.items():
        if name not in pins:
            errors.append(f"board.h has no PIN_NRF905_{name.upper()}")
        elif pins[name] != value:
            errors.append(
                f"pin {name}: profile says {value}, board.h says {pins[name]}")

    match = re.search(
        r"#define\s+NRF905_CONFIG_REGISTERS\s*\\?\s*\{([^}]*)\}", board,
        re.DOTALL)
    if not match:
        errors.append("board.h has no NRF905_CONFIG_REGISTERS initializer")
    else:
        registers = [int(item, 16)
                     for item in re.findall(r"0x[0-9A-Fa-f]{2}", match.group(1))]
        if registers != profile["radio"]["configurationRegisters"]:
            errors.append(
                "radio configuration registers differ from board.h: "
                f"profile {profile['radio']['configurationRegisters']} vs "
                f"board {registers}")

    version_header = (ROOT / "include" / "heru_version.h").read_text(
        encoding="utf-8")
    version_match = re.search(
        r'#define\s+HERU_FIRMWARE_VERSION\s+"([^"]+)"', version_header)
    if not version_match:
        errors.append("heru_version.h has no HERU_FIRMWARE_VERSION")
    elif version_match.group(1) != profile["device"]["firmware"]:
        errors.append(
            "device.firmware differs from heru_version.h: "
            f"profile {profile['device']['firmware']} vs "
            f"header {version_match.group(1)}")

    main_cpp = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
    count_match = re.search(
        r"holdingCount\(\)\s*const\s*override\s*\{\s*return\s+(\d+);",
        main_cpp)
    if not count_match:
        errors.append("could not find holdingCount() in src/main.cpp")
    else:
        count = int(count_match.group(1))
        for register in profile["modbus"]["holdingRegisters"]:
            if register["address"] >= count:
                errors.append(
                    f"register {register['name']} at {register['address']} "
                    f"is outside the {count} holding registers in main.cpp")


def check_profile(profile: dict, errors: list[str]) -> None:
    radio = profile["radio"]
    app = profile["application"]
    frame = app["frame"]
    unit_address = bytes.fromhex(app["unitAddress"].replace(":", ""))
    remote_address = bytes.fromhex(app["remoteAddress"].replace(":", ""))
    payload_width = radio["payloadWidth"]

    if len(unit_address) != 4:
        errors.append("unitAddress must be four bytes")
    if len(remote_address) != 3:
        errors.append("remoteAddress must be three bytes")

    if frame["offsetDestination"] != frame["lengthByteOffset"] + 1:
        errors.append("destination offset must follow the length byte")
    if frame["offsetSource"] != frame["offsetDestination"] + 4:
        errors.append("source offset must follow the four-byte destination")
    if frame["offsetCommand"] != frame["offsetSource"] + 3:
        errors.append("command offset must follow the three-byte source")
    if frame["offsetPayload"] != frame["offsetCommand"] + 2:
        errors.append("payload offset must follow the two-byte command")
    if frame["offsetPayload"] + frame["checksumBytes"] > payload_width:
        errors.append("payload and checksum do not fit the radio payload width")

    responses = {}
    for response in app["responses"]:
        if response["command"] in responses:
            errors.append(f"duplicate response {response['command']}")
        responses[response["command"]] = response

        ranges = []
        for field in response["fields"]:
            size = TYPE_SIZE[field["type"]]
            start = field["offset"]
            end = start + size
            if end > payload_width:
                errors.append(
                    f"{response['name']}.{field['name']} ends at {end}, "
                    f"beyond the {payload_width}-byte payload")
            ranges.append((start, end, field["name"]))
        ranges.sort()
        for previous, current in zip(ranges, ranges[1:]):
            if current[0] < previous[1]:
                errors.append(
                    f"{response['name']}: fields {previous[2]} and "
                    f"{current[2]} overlap")

    command_names = set()
    for command in app["commands"]:
        if command["name"] in command_names:
            errors.append(f"duplicate command name {command['name']}")
        command_names.add(command["name"])

        raw = parse_hex_frame(command["frame"])
        if raw[0] != len(raw) - 1:
            errors.append(
                f"{command['name']}: length byte {raw[0]} does not match "
                f"{len(raw) - 1} following bytes")
        if len(raw) > payload_width:
            errors.append(
                f"{command['name']}: frame is longer than the radio payload")
        if raw[frame["offsetDestination"]:frame["offsetDestination"] + 4] != unit_address:
            errors.append(f"{command['name']}: destination is not the unit address")
        if raw[frame["offsetSource"]:frame["offsetSource"] + 3] != remote_address:
            errors.append(f"{command['name']}: source is not the remote address")
        command_number = int(command["command"], 16)
        observed = int.from_bytes(
            raw[frame["offsetCommand"]:frame["offsetCommand"] + 2], "big")
        if observed != command_number:
            errors.append(
                f"{command['name']}: frame carries 0x{observed:04X}, "
                f"profile says {command['command']}")
        if "response" in command and command["response"] not in responses:
            errors.append(
                f"{command['name']}: response {command['response']} is not "
                "declared")

    addresses = set()
    register_names = set()
    registers = {}
    for register in profile["modbus"]["holdingRegisters"]:
        if register["address"] in addresses:
            errors.append(f"duplicate register address {register['address']}")
        addresses.add(register["address"])
        if register["name"] in register_names:
            errors.append(f"duplicate register name {register['name']}")
        register_names.add(register["name"])
        registers[register["address"]] = register
        if register["type"] != "int16" and "scale" in register:
            errors.append(
                f"register {register['name']} has a scale but type "
                f"{register['type']}")

    entity_ids = set()
    for entity in profile["mqtt"]["entities"]:
        object_id = entity["object_id"]
        if object_id in entity_ids:
            errors.append(f"duplicate MQTT object_id {object_id}")
        entity_ids.add(object_id)
        register = registers.get(entity["register"])
        if register is None:
            errors.append(
                f"MQTT entity {object_id} references missing register "
                f"{entity['register']}")
        elif entity["kind"] == "sensor" and register["access"] != "ro":
            errors.append(
                f"MQTT sensor {object_id} uses writable register "
                f"{register['name']}")
        elif entity["kind"] == "switch" and register["access"] != "rw":
            errors.append(
                f"MQTT switch {object_id} uses read-only register "
                f"{register['name']}")
        if entity["kind"] == "switch" and "command_topic" not in entity:
            errors.append(f"MQTT switch {object_id} has no command topic")
        if entity["state_topic"].startswith("/"):
            errors.append(
                f"MQTT entity {object_id} has a state topic with a leading slash")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", default="schema/heru-device.json",
                        help="path to the device profile")
    args = parser.parse_args()

    profile_path = (ROOT / args.profile).resolve()
    schema_path = profile_path.with_name(profile_path.stem + ".schema.json")
    settings_schema = ROOT / "schema" / "settings.schema.json"

    errors: list[str] = []
    try:
        profile = load_json(profile_path)
    except (OSError, json.JSONDecodeError) as exc:
        print(f"error: cannot read {profile_path}: {exc}", file=sys.stderr)
        return 1

    if not schema_path.exists():
        errors.append(f"missing schema {schema_path}")
    else:
        check_schema(profile_path, schema_path, "device", errors)
    if not settings_schema.exists():
        errors.append(f"missing schema {settings_schema}")
    else:
        try:
            import jsonschema  # type: ignore
            jsonschema.Draft202012Validator.check_schema(
                load_json(settings_schema))
        except ImportError:
            pass
        except jsonschema.SchemaError as exc:  # type: ignore[name-defined]
            errors.append(f"settings schema is invalid: {exc.message}")

        settings_example = ROOT / "schema" / "settings.example.json"
        if not settings_example.exists():
            errors.append(f"missing settings example {settings_example}")
        else:
            check_schema(settings_example, settings_schema, "settings example",
                         errors)

    check_profile(profile, errors)
    read_board(profile, errors)

    if errors:
        print("profile check failed:", file=sys.stderr)
        for error in errors:
            print(f"  - {error}", file=sys.stderr)
        return 1

    print(
        "profile check passed: "
        f"{len(profile['application']['commands'])} commands, "
        f"{len(profile['application']['responses'])} responses, "
        f"{len(profile['modbus']['holdingRegisters'])} holding registers, "
        f"{len(profile['mqtt']['entities'])} MQTT entities, "
        f"firmware {profile['device']['firmware']}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())

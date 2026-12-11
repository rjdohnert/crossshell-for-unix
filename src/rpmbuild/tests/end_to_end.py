import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "fixtures"
WORK = ROOT / "tests" / "_work"


def fail(message):
    raise AssertionError(message)


def run(executable, *args, expected=0):
    result = subprocess.run(
        [str(executable), *map(str, args)],
        cwd=WORK,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    if result.returncode != expected:
        fail(f"command returned {result.returncode}, expected {expected}:\n{result.stdout}")
    return result.stdout


def parse_header(data, offset):
    if data[offset : offset + 4] != bytes.fromhex("8eade801"):
        fail(f"invalid RPM header magic at offset {offset}")
    count, data_size = struct.unpack_from(">II", data, offset + 8)
    data_start = offset + 16 + count * 16
    header_end = data_start + data_size
    entries = {}
    for index in range(count):
        tag, kind, value_offset, item_count = struct.unpack_from(">IIII", data, offset + 16 + index * 16)
        value = data_start + value_offset
        if kind == 6:
            end = data.index(b"\0", value, header_end)
            parsed = data[value:end].decode()
        elif kind == 8:
            parsed = []
            cursor = value
            for _ in range(item_count):
                end = data.index(b"\0", cursor, header_end)
                parsed.append(data[cursor:end].decode())
                cursor = end + 1
        elif kind == 4:
            parsed = list(struct.unpack_from(f">{item_count}I", data, value))
            if item_count == 1 and tag not in {1028, 1037, 1048, 1053, 1112, 1116}:
                parsed = parsed[0]
        elif kind == 3:
            parsed = list(struct.unpack_from(f">{item_count}H", data, value))
            if item_count == 1 and tag != 1030:
                parsed = parsed[0]
        else:
            fail(f"unexpected RPM header tag type {kind} for tag {tag}")
        entries[tag] = parsed
    return entries, header_end


def parse_cpio(data, offset):
    files = {}
    relative_cursor = 0
    while True:
        cursor = offset + relative_cursor
        if data[cursor : cursor + 6] != b"070701":
            fail(f"invalid CPIO newc header at offset {cursor}")
        fields = [int(data[cursor + 6 + i * 8 : cursor + 14 + i * 8], 16) for i in range(13)]
        file_size, name_size = fields[6], fields[11]
        name_start = cursor + 110
        name = data[name_start : name_start + name_size - 1].decode()
        if data[name_start + name_size - 1 : name_start + name_size] != b"\0":
            fail("CPIO filename is not NUL terminated")
        data_relative = (relative_cursor + 110 + name_size + 3) & ~3
        data_start = offset + data_relative
        content = data[data_start : data_start + file_size]
        if len(content) != file_size:
            fail(f"truncated CPIO payload for {name}")
        relative_cursor = (data_relative + file_size + 3) & ~3
        if name == "TRAILER!!!":
            if file_size != 0:
                fail("CPIO trailer contains a payload")
            return files, offset + relative_cursor
        files[name] = content


def verify_package(package_path, expected_payload):
    data = package_path.read_bytes()
    if len(data) < 96 or data[:4] != bytes.fromhex("edabeedb"):
        fail("invalid RPM lead")
    signature, signature_end = parse_header(data, 96)
    main_offset = (signature_end + 7) & ~7
    main, main_end = parse_header(data, main_offset)
    digest = signature.get(273)
    if digest != hashlib.sha256(data[main_offset:main_end]).hexdigest():
        fail("signature header SHA-256 does not match the main header")

    required = {1000: "fixture", 1001: "1.2", 1002: "3", 1004: "End-to-end fixture package", 1014: "MIT"}
    for tag, expected in required.items():
        if main.get(tag) != expected:
            fail(f"RPM header tag {tag} was {main.get(tag)!r}, expected {expected!r}")
    if main.get(1022) != "noarch":
        fail("RPM architecture tag is incorrect")
    if main.get(1049) != ["runtime", "legacy", "compat"] or main.get(1050) != ["2.4", "1", "1.1"]:
        fail("Requires name/version arrays were not parsed correctly")
    if main.get(1048) != [12, 8, 12]:
        fail(f"Requires operators were encoded incorrectly: {main.get(1048)!r}")
    if main.get(1047) != ["fixture-api"] or main.get(1113) != ["1"] or main.get(1112) != [4]:
        fail(
            "Provides dependency arrays were not parsed correctly: "
            f"name={main.get(1047)!r}, version={main.get(1113)!r}, flags={main.get(1112)!r}"
        )
    if main.get(1054) != ["obsolete"] or main.get(1055) != ["4"] or main.get(1053) != [2]:
        fail("Conflicts dependency arrays were not emitted correctly")

    base_names = main.get(1117)
    directory_names = main.get(1118)
    directory_indexes = main.get(1116)
    if not base_names or len(base_names) != len(directory_indexes):
        fail("RPM indexed file list is missing or inconsistent")
    paths = [directory_names[index] + name for name, index in zip(base_names, directory_indexes)]
    if paths != ["/usr/bin/fixture.txt"]:
        fail(f"unexpected RPM file list: {paths!r}")
    if main.get(1028) != [len(expected_payload)]:
        fail("RPM file size metadata is incorrect")
    if main.get(1035) != [hashlib.sha256(expected_payload).hexdigest()]:
        fail("RPM file digest metadata is incorrect")

    payload, payload_end = parse_cpio(data, main_end)
    if payload != {"./usr/bin/fixture.txt": expected_payload}:
        fail(f"unexpected CPIO payload: {payload!r}")
    if payload_end != len(data):
        fail("RPM has unexpected bytes after the CPIO trailer")


def verify_source_package(package_path, expected_spec):
    data = package_path.read_bytes()
    if len(data) < 96 or data[:4] != bytes.fromhex("edabeedb"):
        fail("invalid source RPM lead")
    if struct.unpack_from(">H", data, 6)[0] != 1:
        fail("source RPM lead does not identify a source package")
    signature, signature_end = parse_header(data, 96)
    main_offset = (signature_end + 7) & ~7
    _, main_end = parse_header(data, main_offset)
    if signature.get(273) != hashlib.sha256(data[main_offset:main_end]).hexdigest():
        fail("source RPM header SHA-256 does not match")
    payload, payload_end = parse_cpio(data, main_end)
    if payload != {"./valid.spec": expected_spec}:
        fail(f"unexpected source RPM CPIO payload: {payload!r}")
    if payload_end != len(data):
        fail("source RPM has unexpected bytes after the CPIO trailer")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    executable = args.executable.resolve()
    if not executable.is_file():
        fail(f"rpmbuild executable not found: {executable}")

    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    try:
        buildroot = WORK / "buildroot"
        fixture_file = buildroot / "usr" / "bin" / "fixture.txt"
        fixture_file.parent.mkdir(parents=True)
        payload = b"fixture payload\r\n"
        fixture_file.write_bytes(payload)

        valid_spec = FIXTURES / "valid.spec"
        check_spec = FIXTURES / "check-files.spec"
        check_output = run(executable, "-bl", check_spec, "--buildroot", buildroot)
        if "Check %files passed cleanly" not in check_output:
            fail(f"-bl did not report success:\n{check_output}")
        if (buildroot / "prep-ran.txt").exists():
            fail("-bl unexpectedly executed the %prep section")

        missing_root = WORK / "missing-buildroot"
        missing_root.mkdir()
        missing_output = run(executable, "-bl", valid_spec, "--buildroot", missing_root, expected=1)
        if "File not found" not in missing_output:
            fail(f"-bl did not identify missing %files entries:\n{missing_output}")
        absent_root_output = run(
            executable, "-bl", valid_spec, "--buildroot", WORK / "does-not-exist", expected=1
        )
        if "BUILDROOT" not in absent_root_output:
            fail(f"-bl did not validate the requested buildroot:\n{absent_root_output}")

        for invalid_name in (
            "missing-license.spec",
            "missing-summary.spec",
            "missing-description.spec",
            "unsupported-directive.spec",
            "invalid-dependency.spec",
        ):
            result = run(executable, "-bb", FIXTURES / invalid_name, "--buildroot", buildroot, expected=1)
            if "error:" not in result:
                fail(f"invalid spec {invalid_name} did not provide a diagnostic")

        output = WORK / "fixture.rpm"
        output.write_bytes(b"old package")
        run(executable, "-bb", valid_spec, "--buildroot", buildroot, "--output", output)
        verify_package(output, payload)

        run(executable, "-bs", valid_spec)
        verify_source_package(WORK / "fixture-1.2-3.src.rpm", valid_spec.read_bytes())

        unavailable_output = WORK / "missing-parent" / "fixture.rpm"
        result = run(executable, "-bb", valid_spec, "--buildroot", buildroot, "--output", unavailable_output, expected=1)
        if "temporary package file" not in result:
            fail(f"output creation failure was not reported:\n{result}")
        if list(WORK.rglob("*.tmp.*")):
            fail("failed package output left an unpublished temporary file")
    finally:
        shutil.rmtree(WORK, ignore_errors=True)

    print("rpmbuild end-to-end fixtures passed")


if __name__ == "__main__":
    main()

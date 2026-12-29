"""Offline packaging checks for the three builds of this fixture only."""

import struct
import unittest
from pathlib import Path
from zipfile import ZipFile


OUTPUT = Path(__file__).resolve().parent / "build" / "outputs" / "apk"
MACHINES = {"arm64-v8a": 183, "x86_64": 62}
MATRIX = {"armOnly": ("arm64-v8a",), "x64Only": ("x86_64",), "dual": tuple(MACHINES)}


def check_layout(entries, abis):
    """Check exact member names, including duplicates, and the ELF machine type."""
    expected = {f"lib/{abi}/libabi_probe.so": MACHINES[abi] for abi in abis}
    if sorted(name for name, _ in entries) != sorted(expected):
        raise ValueError("native library set mismatch")
    for name, header in entries:
        if len(header) != 64 or header[:7] != bytes.fromhex("7f454c46020101"):
            raise ValueError(f"invalid ELF64 header: {name}")
        kind, machine, version = struct.unpack_from("<HHI", header, 16)
        if (kind, machine, version) != (3, expected[name], 1):
            raise ValueError(f"unexpected ELF type or machine: {name}")


class FixturePackages(unittest.TestCase):
    def check_variant(self, flavor):
        apks = list((OUTPUT / flavor / "release").glob("*.apk"))
        self.assertEqual(len(apks), 1, f"expected one {flavor} APK; run assembleRelease first")
        with ZipFile(apks[0]) as apk:
            self.assertIsNone(apk.testzip())
            self.assertIn("AndroidManifest.xml", apk.namelist())
            self.assertIn("classes.dex", apk.namelist())
            entries = []
            for info in apk.infolist():
                if info.filename.startswith("lib/") and info.filename.endswith(".so"):
                    with apk.open(info) as lib:
                        entries.append((info.filename, lib.read(64)))
            check_layout(entries, MATRIX[flavor])
            print(flavor, sorted(name for name, _ in entries))

    def test_arm(self):
        self.check_variant("armOnly")

    def test_x64(self):
        self.check_variant("x64Only")

    def test_dual(self):
        self.check_variant("dual")


class LayoutRules(unittest.TestCase):
    def setUp(self):
        self.arm = "lib/arm64-v8a/libabi_probe.so"
        self.x64 = "lib/x86_64/libabi_probe.so"
        self.h = bytearray(64)
        self.h[:7] = bytes.fromhex("7f454c46020101")
        struct.pack_into("<HHI", self.h, 16, 3, 183, 1)

    def test_missing_abi(self):
        with self.assertRaisesRegex(ValueError, "library set"):
            check_layout([(self.arm, self.h)], MATRIX["dual"])

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, "library set"):
            check_layout([(self.arm, self.h)] * 2, MATRIX["armOnly"])

    def test_extra_library(self):
        with self.assertRaisesRegex(ValueError, "library set"):
            check_layout([(self.arm, self.h), ("lib/arm64-v8a/extra.so", self.h)], MATRIX["armOnly"])

    def test_wrong_machine(self):
        with self.assertRaisesRegex(ValueError, "machine"):
            check_layout([(self.x64, self.h)], MATRIX["x64Only"])

    def test_truncated(self):
        with self.assertRaisesRegex(ValueError, "ELF64"):
            check_layout([(self.arm, self.h[:12])], MATRIX["armOnly"])

    def test_wrong_class(self):
        self.h[4] = 1
        with self.assertRaisesRegex(ValueError, "ELF64"):
            check_layout([(self.arm, self.h)], MATRIX["armOnly"])


if __name__ == "__main__":
    unittest.main(verbosity=2)

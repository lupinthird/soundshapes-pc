import struct
import unittest

from ps3_native_inventory import Elf, host_bindings, registrations


def fixture():
    data = bytearray(0x400)
    data[:6] = b"\x7fELF\x02\x02"
    struct.pack_into(">H", data, 18, 21)
    struct.pack_into(">Q", data, 32, 64)
    struct.pack_into(">HH", data, 54, 56, 2)
    struct.pack_into(">IIQQQQQQ", data, 64, 1, 5, 0x100, 0x10000, 0, 0x100, 0x100, 4)
    struct.pack_into(">IIQQQQQQ", data, 120, 1, 6, 0x200, 0x50000, 0, 0x200, 0x300, 4)
    data[0x100:0x105] = b"first"
    data[0x110:0x116] = b"second"
    struct.pack_into(">II", data, 0x200, 0x10080, 0x50240)
    struct.pack_into(">II", data, 0x208, 0x10084, 0x50240)
    struct.pack_into(">III", data, 0x280, 0x10000, 0x50000, 0)
    struct.pack_into(">III", data, 0x28c, 0x10010, 0x50008, 1)
    return data


class InventoryTests(unittest.TestCase):
    def test_translates_noncontiguous_segments_and_bss_toc(self):
        entries = registrations(Elf(fixture()))
        self.assertEqual([entry["name"] for entry in entries], ["first", "second"])
        self.assertEqual(entries[0]["record_va"], "0x50080")
        self.assertEqual(entries[1]["code_va"], "0x10084")

    def test_rejects_nonexecutable_descriptors_and_short_runs(self):
        data = fixture()
        struct.pack_into(">I", data, 0x208, 0x50020)
        elf = Elf(data)
        self.assertEqual(registrations(elf), [])
        self.assertEqual([entry["name"] for entry in registrations(elf, 1)], ["first"])

    def test_rejects_truncated_segment(self):
        with self.assertRaisesRegex(ValueError, "load segment"):
            Elf(fixture()[:-1])

    def test_cross_references_overloaded_method_names_without_claiming_coverage(self):
        bindings = host_bindings(
            'machine.RegisterLibraryFunction("setSpeed", gm_dataSpeed, "Physics");\n'
            'bindMethod(machine, body, "setSpeed", gm_bodySpeed);\n'
            'bindMethod(machine, body, dynamicName, gm_dynamic);\n'
        )
        self.assertEqual(bindings["setSpeed"], {"gm_dataSpeed:1", "gm_bodySpeed:2"})
        self.assertNotIn("dynamicName", bindings)


if __name__ == "__main__":
    unittest.main()

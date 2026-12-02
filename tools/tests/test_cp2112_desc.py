"""Статическая проверка HID report descriptor CP2112.

Парсит массив cp2112_report_desc из bridge/usb_cp2112.c и сверяет
report ID/типы/размеры с тем, что ожидает drivers/hid/hid-cp2112.c.
"""

import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "bridge", "usb_cp2112.c")


def load_descriptor() -> bytes:
    text = open(SRC, encoding="utf-8").read()
    match = re.search(
        r"cp2112_report_desc\[\]\s*=\s*\{(.*?)\};", text, re.S)
    if not match:
        raise AssertionError("cp2112_report_desc не найден")
    body = match.group(1)
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", body))


def parse_items(desc: bytes):
    """Возвращает {(kind, report_id): размер в байтах}."""
    pos = 0
    report_id = 0
    report_size = 0
    report_count = 0
    reports = {}
    while pos < len(desc):
        prefix = desc[pos]
        pos += 1
        if prefix == 0xFE:
            raise AssertionError("long items не поддерживаются")
        size_code = prefix & 0x03
        nbytes = 4 if size_code == 3 else size_code
        data = desc[pos:pos + nbytes]
        pos += nbytes
        value = int.from_bytes(data, "little") if data else 0
        item_type = (prefix >> 2) & 0x03
        tag = (prefix >> 4) & 0x0F

        if item_type == 1:  # global
            if tag == 0x7:  # report size
                report_size = value
            elif tag == 0x8:  # report id
                report_id = value
            elif tag == 0x9:  # report count
                report_count = value
        elif item_type == 0:  # main
            kind = {0x8: "input", 0x9: "output", 0xB: "feature"}.get(tag)
            if kind:
                bits = report_size * report_count
                if bits % 8:
                    raise AssertionError("размер отчёта не кратен байту")
                reports[(kind, report_id)] = bits // 8
    return reports


class Cp2112DescriptorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.reports = parse_items(load_descriptor())

    def test_feature_reports(self):
        expected = {
            0x01: 1, 0x02: 5, 0x03: 2, 0x04: 3, 0x05: 3, 0x06: 14,
            0x20: 2, 0x21: 10, 0x22: 62, 0x23: 62, 0x24: 62,
        }
        for rid, size in expected.items():
            self.assertEqual(self.reports.get(("feature", rid)), size,
                             f"feature 0x{rid:02x}")

    def test_output_reports(self):
        for rid in (0x10, 0x11, 0x12, 0x14, 0x15, 0x17):
            self.assertEqual(self.reports.get(("output", rid)), 63,
                             f"output 0x{rid:02x}")

    def test_input_reports(self):
        for rid in (0x13, 0x16):
            self.assertEqual(self.reports.get(("input", rid)), 63,
                             f"input 0x{rid:02x}")


if __name__ == "__main__":
    unittest.main()
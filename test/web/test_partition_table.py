"""tools/partition_table.py and what must agree with partitions.csv."""
import re
import unittest

from webtest_common import REPO

import partition_table as pt

APP_ALIGN = 0x10000
FLASH_SIZE = re.compile(r"^CONFIG_ESPTOOLPY_FLASHSIZE_(\d+)MB=y", re.M)


def check_table(test, parts, flash_bytes):
    test.assertTrue(parts)
    end = pt.FIRST_FREE
    for p in sorted(parts, key=lambda p: p.offset):
        test.assertGreaterEqual(p.offset, end, "%s overlaps" % p.name)
        if p.type == "app":
            test.assertEqual(p.offset % APP_ALIGN, 0, "%s not aligned" % p.name)
            test.assertEqual(p.size % APP_ALIGN, 0, "%s size" % p.name)
        end = p.offset + p.size
    test.assertLessEqual(end, flash_bytes)


class Parse(unittest.TestCase):
    def test_numbers_and_comments(self):
        parts = pt.parse("# c\n\nnvs, data, nvs, 0x9000, 24K\nota_0, app, ota_0, 0x20000, 2M\n")
        self.assertEqual(parts[0], pt.Partition("nvs", "data", "nvs", 0x9000, 24 * 1024))
        self.assertEqual(parts[1].size, 2 * 1024 * 1024)

    def test_empty_offset_follows_and_aligns(self):
        parts = pt.parse("nvs,data,nvs,,0x6000\nota_0,app,ota_0,,1M\nd,data,fat,,4K\n")
        self.assertEqual([p.offset for p in parts], [0x9000, 0x10000, 0x110000])

    def test_smallest_app_slot_ignores_data(self):
        parts = pt.parse("a,app,ota_0,0x10000,3M\nb,app,ota_1,,2M\nn,data,nvs,,1K\n")
        self.assertEqual(pt.smallest_app_slot(parts), 2 * 1024 * 1024)

    def test_errors_name_the_line(self):
        for text in ("nvs,data,nvs,0x9000\n", "# c\nnvs,data,nvs,0x9000,big\n"):
            with self.assertRaisesRegex(ValueError, "line [12]"):
                pt.parse(text)

    def test_no_app_partition(self):
        with self.assertRaises(ValueError):
            pt.smallest_app_slot(pt.parse("nvs,data,nvs,0x9000,24K\n"))


class Shipped(unittest.TestCase):
    def test_table_is_sane(self):
        parts = pt.load()
        self.assertEqual({p.name for p in parts}, {"nvs", "otadata", "phy_init", "ota_0", "ota_1"})
        flash = FLASH_SIZE.search((REPO / "sdkconfig.defaults").read_text(encoding="utf-8"))
        check_table(self, parts, int(flash.group(1)) * 1024 * 1024)

    def test_config_files_agree_with_the_table(self):
        if not (REPO / "platformio.ini").is_file():
            self.skipTest("no PlatformIO project")
        defaults = (REPO / "sdkconfig.defaults").read_text(encoding="utf-8")
        ini = (REPO / "platformio.ini").read_text(encoding="utf-8")
        name = pt.DEFAULT_CSV.rsplit("/", 1)[-1]
        self.assertIn('CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="%s"' % name, defaults)
        self.assertIn('CONFIG_PARTITION_TABLE_FILENAME="%s"' % name, defaults)
        self.assertRegex(ini, r"(?m)^board_build\.partitions = %s$" % re.escape(name))
        flash = FLASH_SIZE.search(defaults)
        self.assertIsNotNone(flash)
        check_table(self, pt.load(), int(flash.group(1)) * 1024 * 1024)


if __name__ == "__main__":
    unittest.main()

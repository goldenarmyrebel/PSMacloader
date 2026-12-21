import struct
import unittest
import zlib

from inspect_firmware import HEADER, inspect


def fixture(payload=b"abcd"):
    return HEADER.pack(HEADER.size + len(payload), HEADER.size, 1, 0, 11, 5,
                       42, len(payload), HEADER.size, zlib.crc32(payload)) + payload


class InspectTest(unittest.TestCase):
    def test_header(self):
        info = inspect(fixture())
        self.assertEqual(info["ip"], "11.5")
        self.assertEqual(info["bytes"], 4)
        self.assertTrue(info["crc_matches_payload"])

    def test_every_truncation(self):
        blob = fixture()
        for n in range(len(blob)):
            with self.subTest(n=n), self.assertRaises(ValueError):
                inspect(blob[:n])

    def test_bad_ranges(self):
        for field, val in ((4, 65536), (4, 2), (20, 0), (20, 0xffffffff),
                           (24, 0), (24, 0xffffffff)):
            blob = bytearray(fixture())
            struct.pack_into("<I", blob, field, val)
            with self.subTest(field=field, val=val), self.assertRaises(ValueError):
                inspect(blob)

    def test_scheduler_regions(self):
        header_size = HEADER.size + 40
        payload = b"code1234"
        blob = HEADER.pack(header_size + len(payload), header_size, 1, 0, 11, 0,
                           42, len(payload), header_size, zlib.crc32(payload))
        blob += struct.pack("<10I", 0, 4, header_size, 0, 4, header_size + 4, 0, 0, 0, 0)
        blob += payload
        self.assertEqual(inspect(blob, scheduler=True)["data_bytes"], 4)
        for bad_offset in (header_size, header_size - 1, header_size + 5, 0xffffffff):
            altered = bytearray(blob)
            struct.pack_into("<I", altered, HEADER.size + 20, bad_offset)
            with self.subTest(bad_offset=bad_offset), self.assertRaises(ValueError):
                inspect(altered, scheduler=True)

    def test_crc_is_observation_not_authentication(self):
        blob = fixture()
        self.assertFalse(inspect(blob[:-1] + b"z")["crc_matches_payload"])

    def test_crc_after_common_header(self):
        # AMD's real images: the crc covers everything after the 32-byte header, with the array offset beyond it
        body = b"x" * 16 + b"abcd"
        blob = HEADER.pack(HEADER.size + len(body), HEADER.size + 16, 1, 0, 11, 5, 42, 4, HEADER.size + 16,
                           zlib.crc32(body)) + body
        info = inspect(blob)
        self.assertTrue(info["crc_matches_after_header"])
        self.assertFalse(info["crc_matches_payload"])
        self.assertFalse(inspect(blob[:-1] + b"z")["crc_matches_after_header"])


if __name__ == "__main__":
    unittest.main()

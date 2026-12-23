"""Run python test_forever_fog.py. No game installation required."""

from contextlib import redirect_stdout
from io import StringIO
from struct import pack
import unittest

from sync_forever_fog import merge, parse


class FogTracks(unittest.TestCase):
    original = (b'# test\r\nV 2\r\n'
                b'F 7410 0 0 9 AABBCC ABCDEF 010203 0 0.15 1 0 0 0 0 1 0 1 1\r\n'
                b'F 7410 1920 2 11 000000 000000 000000 0 0.3 1 0 0 0 0 1 0 1 1\r\n'
                b'F 8000 0 0 8 ABCDEF 000000 000000 0 0.1 1 0 0 0 0 1 0 0 1\r\n'
                b'F 9040000 0 2 15 000000 000000 000000 0 .4 1 0 0 0 0 1 0 1 1\r\n')
    values = (11, 0x112233, 0x123, 0xFFFFFF, 100, 0.1608695685863495, 0.5,
              0.4, 100, 0.2, -10, 1, 0.9, 2, 1.25)

    def test_replaces_mapped_tracks_in_time_order(self):
        mapped = {7410, 7905, 9040000}
        source = {key: self.values for key in [(7905, 0, 1), (8000, 0, 1),
                                                (7410, 1440, 2), (7410, 0, 0)]}
        with redirect_stdout(StringIO()):
            result = merge(self.original, mapped, source)
            self.assertEqual(merge(result, mapped, source), result)
        rows = parse(result)[1]
        self.assertEqual(list(rows), [(7410, 0, 0), (7410, 1440, 2), (7905, 0, 1),
                                      (8000, 0, 0), (9040000, 0, 2)])
        self.assertEqual(result.splitlines(True)[-2:], self.original.splitlines(True)[-2:])
        fields = rows[7905, 0, 1].split()
        self.assertEqual(fields[4:8], ['11', '112233', '000123', 'FFFFFF'])
        self.assertEqual(pack('<11f', *map(float, fields[8:])), pack('<11f', *self.values[4:]))

    def test_rejects_unrelated_or_invalid_data(self):
        with self.assertRaises(ValueError):
            merge(self.original, {7410}, {(7905, 0, 1): self.values})
        for invalid in (self.original.replace(b'V 2', b'V 1'),
                        self.original.replace(b'1920 2', b'1920 3'),
                        self.original.replace(b'1920 2', b'0 0'),
                        self.original.replace(b'1920 2 11', b'1920 2 1')):
            with self.assertRaises(ValueError):
                parse(invalid)


if __name__ == '__main__':
    unittest.main()

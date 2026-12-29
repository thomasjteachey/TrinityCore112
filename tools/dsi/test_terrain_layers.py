"""Run with python -m unittest discover -s tools/dsi -p test_terrain_layers.py."""
import struct
import unittest

import numpy as np

import terrain_layers as terrain


class TerrainLayersTest(unittest.TestCase):
    def setUp(self):
        # A converted ADT with a single populated MCIN entry at (3, 2).
        self.names = [f'tileset/ground{i}.blp' for i in range(8)]
        names = ('\0'.join(self.names) + '\0').encode()
        index = bytearray(4096)
        struct.pack_into('<I', index, 35 * 16, 20 + 64 + 8 + 4096 + 8 + len(names))
        self.adt = (b'REVM' + bytes(8) + b'RDHM' + bytes(8) + struct.pack('<II', 64, 64 + 4104)
                    + bytes(52) + b'NICM' + struct.pack('<I', 4096) + index
                    + b'XETM' + struct.pack('<I', len(names)) + names
                    + b'KNCM' + bytes(8) + struct.pack('<III', 3, 2, 4))
        self.layers = [dict(tex=i, flags=0 if i == 0 else 0x300) for i in range(8)]
        self.tile = dict(textures=self.names.copy(), chunks=[dict(ix=3, iy=2, layers=self.layers)])

    @staticmethod
    def weights(layers):
        # Pure layers and mixed weights, including zero residual base.
        w = np.zeros((len(layers), 64, 64), dtype=np.float32)
        w[:, :, :8] = 1 / len(layers)
        for x in range(8, 64):
            w[x % len(layers), :, x] = 1
        return w

    def test_preserves_fallback_and_all_channels(self):
        for count in range(8, 4, -1):
            del self.layers[count:]
            out = terrain.extend(self.adt, self.tile, self.weights)
            self.assertEqual(terrain.original(out), self.adt)
            self.assertEqual(terrain.extend(out, self.tile, self.weights), out)
            slots = struct.unpack_from('<256H', out, len(out) - terrain.FOOTER)
            self.assertEqual((sum(slots), slots[35]), (1, 1))
            start = len(self.adt) + 8
            self.assertEqual(struct.unpack_from('<8I', out, start), tuple(range(count)) + (0,) * (8-count))
            maps = np.frombuffer(out, np.uint8, 32768, start+32).reshape(2, 64, 64, 4)
            self.assertTrue((maps[0, :, :, 3] == 255).all())
            planes = maps.transpose(0, 3, 1, 2).reshape(8, 64, 64)[[3, 2, 1, 0, 6, 5, 4, 7]].astype(int)
            planes[0] -= planes[1:].sum(0)
            self.assertFalse(planes[count:].any())
            np.testing.assert_allclose(planes[:count], self.weights(self.layers) * 255, atol=1)
        del self.layers[4:]
        self.assertEqual(terrain.extend(self.adt, self.tile, self.weights), self.adt)

    def test_rejects_bad_inputs(self):
        with self.assertRaises(ValueError):
            terrain.original(self.adt + b'junkMCL8')
        self.layers.append(self.layers[0])
        with self.assertRaises(ValueError):
            terrain.extend(self.adt, self.tile, self.weights)
        self.layers.pop()
        self.tile['textures'].reverse()
        with self.assertRaises(ValueError):
            terrain.extend(self.adt, self.tile, self.weights)


if __name__ == '__main__':
    unittest.main()

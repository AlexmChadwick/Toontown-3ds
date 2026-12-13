"""Run with python3 -B tools/release/test_verify_content.py. No CIA needed."""
import struct
import unittest

if __package__:
    from . import verify_content as vc
else:
    import verify_content as vc


def blz(tokens, prefix=b""):
    """A makerom style bottom-up LZ blob. tokens run from the end of the output toward the
    start: bytes for a literal, (count, back) for a copy of count bytes from back above."""
    body = bytearray()
    for i in range(0, len(tokens), 8):
        group = tokens[i:i + 8]
        flags = 0
        chunk = bytearray()
        for k, token in enumerate(group):
            if isinstance(token, tuple):
                count, back = token
                flags |= 0x80 >> k
                pair = (count - 3) << 12 | (back - 3)
                chunk = bytes((pair & 0xFF, pair >> 8)) + chunk
            else:
                chunk = token + chunk
        body = chunk + bytes((flags,)) + body
    produced = sum(t[0] if isinstance(t, tuple) else 1 for t in tokens)
    header = 8
    data = prefix + bytes(body)
    footer = struct.pack("<II", (len(body) + header) | header << 24, produced - len(body) - header)
    return data + footer


class VerifyContent(unittest.TestCase):
    def test_title_version(self):
        self.assertEqual(vc.title_version("1.0.2"), 1 << 10 | 2)
        self.assertEqual(vc.title_version("0.63.15"), 63 << 4 | 15)
        with self.assertRaises(ValueError):
            vc.title_version("1.0.16")

    def test_blz_literals_and_copies(self):
        # Decoded from the top of the buffer down: "XYZ" and "ABC" literals, then 36 bytes
        # repeating the three above them. The uncompressed prefix stays in place.
        tokens = [b"Z", b"Y", b"X", b"C", b"B", b"A", (18, 3), (18, 3), b"Q"]
        out = vc.blz_decompress(blz(tokens, b"head"))
        self.assertEqual(out, b"head" + b"Q" + b"ABC" * 13 + b"XYZ")

    def test_blz_rejects_bad_footer(self):
        for data in (b"short", struct.pack("<II", 100 | 8 << 24, 0), struct.pack("<II", 8 | 9 << 24, 0)):
            with self.subTest(data=data), self.assertRaises(ValueError):
                vc.blz_decompress(data)


if __name__ == "__main__":
    unittest.main()

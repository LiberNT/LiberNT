# PROJECT:     LiberNT printing tests
# LICENSE:     GPL-2.0-or-later
# PURPOSE:     Verify all decoded pixels with an independent CUPS reader
"""Run from a directory containing pwg_test and pwg_decode."""

import subprocess
import unittest


def page(width, height, index):
    """Make an asymmetric LntFile page with four distinct corners."""
    def point(pixels):
        return f"{pixels * 24 // 100}.{pixels * 24 % 100:02d}"

    def pack(row):
        return b"".join(bytes([len(row[i:i+128]) - 1]) + row[i:i+128]
                        for i in range(0, len(row), 128))

    red, green, blue = b"\xff\0\0", b"\0\xff\0", b"\0\0\xff"
    top = pack(red * 2 + b"\xff" * (3 * (width - 3)) + green)
    bottom = pack(blue + b"\xff" * (3 * (width - 2)) + b"\0\0\0")
    n, rem = divmod(width * 3, 128)
    middle = b"\x81\xff" * n + bytes([257 - rem, 255])
    data = top + middle * (height - 2) + bottom + b"\x80"
    w, h = point(width), point(height)
    obj = 3 + index * 4
    cmd = f"q {w} 0 0 {h} 0 0 cm /Im0 Do Q\n"
    return (f"{obj} 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w} {h}] "
            f"/Resources << /XObject << /Im0 {obj+2} 0 R >> >> /Contents {obj+1} 0 R >>\nendobj\n"
            f"{obj+1} 0 obj\n<< /Length {len(cmd)} >>\nstream\n{cmd}endstream\nendobj\n"
            f"{obj+2} 0 obj\n<< /Type /XObject /Subtype /Image /Width {width} /Height {height} "
            f"/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /RunLengthDecode /Length "
            f"{obj+3} 0 R >>\nstream\n").encode() + data + (
            f"\nendstream\nendobj\n{obj+3} 0 obj\n{len(data)}\nendobj\n").encode()


def document(sizes):
    """Wrap the test images in the renderer's object layout."""
    data = b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n"
    kids = ""
    offsets = {}
    for i, size in enumerate(sizes):
        part = page(*size, i)
        kids += f" {3+4*i} 0 R"
        for obj in range(3 + 4*i, 7 + 4*i):
            offsets[obj] = len(data) + part.index(f"{obj} 0 obj\n".encode())
        data += part
    offsets[2] = len(data)
    data += f"2 0 obj\n<< /Type /Pages /Kids [{kids} ] /Count {len(sizes)} >>\nendobj\n".encode()
    offsets[1] = len(data)
    data += b"1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
    start = len(data)
    count = len(offsets) + 1
    data += f"xref\n0 {count}\n0000000000 65535 f \n".encode()
    data += b"".join(f"{offsets[i]:010d} 00000 n \n".encode() for i in range(1, count))
    return data + f"trailer\n<< /Size {count} /Root 1 0 R >>\nstartxref\n{start}\n%%EOF\n".encode()


def encode(data, channels=1, sides=0, back=0, media=7, success=True):
    result = subprocess.run(["./pwg_test", *map(str, (media, channels, sides, back))],
                            input=data, capture_output=True, check=success)
    if not success and (result.returncode != 1 or result.stdout):
        raise AssertionError("expected rejection without partial output")
    return result.stdout


class RasterTests(unittest.TestCase):
    def check_pages(self, sizes, name, channels, sides, back, transforms):
        data = encode(document(sizes), channels, sides, back)
        self.assertEqual(data[:4], b"RaS2")
        decoded = subprocess.run(["./pwg_decode"], input=data, capture_output=True, check=True)
        headers = decoded.stderr.decode().splitlines()
        self.assertEqual(len(headers), len(sizes))
        offset = 0
        for (w, h), header, (dx, dy) in zip(sizes, headers, transforms):
            width, height = sorted((w, h))
            self.assertEqual(header, f"{width} {height} {channels} {int(bool(sides))} "
                                     f"{int(sides == 2)} {dx} {dy} {name}")
            expected = bytearray(b"\xff") * (width * height * channels)
            for x, y, rgb, gray in [(0, 0, (255, 0, 0), 77), (1, 0, (255, 0, 0), 77),
                                    (w-1, 0, (0, 255, 0), 149), (0, h-1, (0, 0, 255), 29),
                                    (w-1, h-1, (0, 0, 0), 0)]:
                if w > h:
                    x, y = h-1-y, x
                if dx < 0:
                    x = width-1-x
                if dy < 0:
                    y = height-1-y
                pos = (width*y+x)*channels
                expected[pos:pos+channels] = bytes(rgb if channels == 3 else [gray])
            self.assertTrue(decoded.stdout[offset:offset+len(expected)] == expected)
            offset += len(expected)
        self.assertEqual(len(decoded.stdout), offset)

    def test_duplex(self):
        for sides, back, transform in [(1, 2, (-1, -1)), (2, 3, (-1, -1)),
                                       (1, 1, (1, -1)), (2, 1, (-1, 1)),
                                       (1, 0, (1, 1)), (2, 2, (1, 1))]:
            with self.subTest(sides=sides, back=back):
                self.check_pages([(2550, 3300), (3300, 2550) if sides == 1 else (2550, 3300),
                                  (2550, 3300)], "na_letter_8.5x11in", 3 if back == 2 else 1,
                                 sides, back, [(1, 1), transform, (1, 1)])

    def test_media(self):
        self.check_pages([(2480, 3508)], "iso_a4_210x297mm", 1, 0, 0, [(1, 1)])
        self.check_pages([(4200, 2550)], "na_legal_8.5x14in", 3, 0, 0, [(1, 1)])

    def test_reject(self):
        source = document([(2550, 3300)])
        encode(source, channels=2, success=False)
        encode(source, media=1, success=False)
        encode(source, back=4, success=False)
        encode(source[:-1], success=False)
        encode(source[:10000], success=False)
        encode(document([(2550, 4201)]), success=False)
        encode(document([(2550, 3300), (2480, 3508)]), success=False)
        truncated = encode(source)[:-128]
        result = subprocess.run(["./pwg_decode"], input=truncated, capture_output=True)
        self.assertEqual(result.returncode, 1)


if __name__ == "__main__":
    unittest.main()

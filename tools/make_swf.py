"""Writes an empty SWF 8 (ActionScript 2) stage, 1920 x 1080, for the Director overlay.
The plugin draws everything into it at run time (createEmptyMovieClip, drawing API, createTextField).
Usage: python3 make_swf.py <out.swf>"""
import struct
import sys


def rect_bits(xmin, xmax, ymin, ymax):
    vals = [xmin, xmax, ymin, ymax]
    nbits = max(v.bit_length() for v in vals) + 1  # signed
    bits = format(nbits, "05b") + "".join(format(v & ((1 << nbits) - 1), "0{}b".format(nbits)) for v in vals)
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))


def tag(code, body=b""):
    if len(body) < 63:
        return struct.pack("<H", (code << 6) | len(body)) + body
    return struct.pack("<HI", (code << 6) | 63, len(body)) + body


def main(out):
    header_rest = rect_bits(0, 1920 * 20, 0, 1080 * 20) + struct.pack("<HH", 30 << 8, 1)  # 30 fps, 1 frame
    tags = tag(69, struct.pack("<I", 0))  # FileAttributes: AS2, no network flag
    tags += tag(1)  # ShowFrame
    tags += tag(0)  # End
    body = header_rest + tags
    data = b"FWS" + bytes([8]) + struct.pack("<I", 8 + len(body)) + body
    with open(out, "wb") as f:
        f.write(data)
    print("wrote", out, len(data), "bytes")


if __name__ == "__main__":
    main(sys.argv[1])

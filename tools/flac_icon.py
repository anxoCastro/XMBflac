#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws XMBflac's "FLAC" codec icon and writes it as src/flac_icon_data.c.

    python3 tools/flac_icon.py [--rco music_browser_plugin.rco] [--png icon.png]

The icon is drawn here (no Sony artwork), in the style of the XMB's codec
labels: a white 72x14 label with the text cut out, then stored as the XMB
wants it: a GIM image, RLZ-compressed. The plugin puts it, as the PSP loads
its music_browser_plugin.rco, in place of the unused image
music_tex_arrow_shadow (see src/rco_icon.c), so the compressed icon must
fit in that image's 352 bytes and decompress to its 2000.

The output is committed, so building the plugin needs neither Pillow nor a
font. With --rco, also checks the result against your console's RCO:
that the replaced bytes are the expected ones and that the icon decodes.
"""
import argparse
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rlz  # noqa: E402

# What the icon replaces, in the 6.60/6.61 music_browser_plugin.rco.
RCO_SIZE = 56828
SLOT_OFFSET = 0xDBAC                # pImgData + the image's data offset
SLOT_SIZE = 352                     # compressed
SLOT_UNPACKED = 2000
SLOT_CRC = 0x44E47123               # CRC-32 of the original 352 bytes

W, H = 72, 14
LEVELS = 16                         # alpha levels, as the XMB's own labels
TEXT = "FLAC"
FONTS = (
    "/usr/share/fonts/opentype/urw-base35/NimbusSans-Bold.otf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
)
FONT_SIZE = 11
TEXT_TOP = 3                        # row of the top of the capitals
LABEL = (7, 1, 59, 13)              # x0, y0, x1, y1, exclusive
SS = 8                              # supersampling


def draw():
    """The icon as W*H alpha values (white), 0..255."""
    from PIL import Image, ImageDraw, ImageFont
    font_path = next((f for f in FONTS if os.path.exists(f)), None)
    if not font_path:
        sys.exit("no font found: install fonts-urw-base35 or fonts-dejavu")

    big = Image.new("L", (W * SS, H * SS), 0)
    d = ImageDraw.Draw(big)
    x0, y0, x1, y1 = (v * SS for v in LABEL)
    d.rounded_rectangle((x0, y0, x1 - 1, y1 - 1), radius=int(1.5 * SS), fill=255)
    # Sound arcs right of the label, like the other codec icons.
    d.arc((52 * SS, 0 * SS, 67 * SS, 14 * SS - 1), -62, 62, fill=255, width=int(2 * SS))
    d.arc((46 * SS, 2 * SS, 63 * SS, 12 * SS - 1), -34, 34, fill=255, width=int(2 * SS))

    font = ImageFont.truetype(font_path, FONT_SIZE * SS)
    bb = d.textbbox((0, 0), TEXT, font=font)
    cx = (LABEL[0] + LABEL[2]) / 2 * SS
    d.text((cx - (bb[2] - bb[0]) / 2 - bb[0], TEXT_TOP * SS - bb[1]), TEXT, font=font, fill=0)

    small = big.resize((W, H), Image.BOX)
    return list(small.tobytes())


def swizzle(buf, wbytes, h):
    """Linear rows -> the GE's 16-byte x 8-row blocks."""
    out = bytearray(len(buf))
    i = 0
    for by in range(0, h, 8):
        for bx in range(wbytes // 16):
            for y in range(by, by + 8):
                out[i:i + 16] = buf[y * wbytes + bx * 16:y * wbytes + bx * 16 + 16]
                i += 16
    return bytes(out)


def block(bid, payload, container=False):
    size = 16 + len(payload)
    return struct.pack("<HHIII", bid, 0x10, size, 16 if container else size, 16) + payload


def picture_header(fmt, order, w, h, bpp, pitch_align, h_align, level_type, data_len):
    hdr = struct.pack("<10H2H4I4H", 48, 0, fmt, order, w, h, bpp, pitch_align, h_align, 2,
                      0, 0, 48, 64, 64 + data_len, 0, level_type, 1, 3, 1)
    return hdr + struct.pack("<I", 64) + bytes(12)


def build_gim(alpha):
    """An index4 GIM with a 16-colour palette, padded with a file info block
    to exactly SLOT_UNPACKED bytes. The XMB's own labels are index8 with 256
    colours, which would not fit compressed: they only use 16 colours."""
    palette = b"".join(bytes((255, 255, 255, i * 255 // (LEVELS - 1))) for i in range(LEVELS))
    pitch, rows = 48, 16                # 72 px at 4 bits, aligned to 16 bytes x 8 rows
    lin = bytearray(pitch * rows)
    for y in range(H):
        for x in range(W):
            level = (alpha[y * W + x] * (LEVELS - 1) + 127) // 255
            lin[y * pitch + x // 2] |= level << (4 * (x & 1))   # left pixel in the low nibble
    pixels = swizzle(bytes(lin), pitch, rows)

    pal = block(5, picture_header(3, 0, LEVELS, 1, 32, 16, 1, 2, len(palette)) + palette)
    img = block(4, picture_header(4, 1, W, H, 4, 16, 8, 1, len(pixels)) + pixels)
    picture = block(3, pal + img, container=True)
    used = 16 + 16 + len(picture) + 16  # magic, root, picture, info header
    if used > SLOT_UNPACKED:
        sys.exit(f"GIM too big: {used} > {SLOT_UNPACKED}")
    info = block(0xFF, bytes(SLOT_UNPACKED - used))
    gim = b"MIG.00.1PSP\0" + bytes(4) + block(2, picture + info, container=True)
    assert len(gim) == SLOT_UNPACKED
    return gim


def preview(gim_pixels_alpha, path):
    from PIL import Image
    im = Image.new("RGBA", (W, H))
    im.putdata([(255, 255, 255, a) for a in gim_pixels_alpha])
    bg = Image.new("RGBA", (W, H), (40, 60, 120, 255))
    bg.alpha_composite(im)
    bg.resize((W * 8, H * 8), Image.NEAREST).save(path)


def c_source(data):
    lines = []
    for i in range(0, len(data), 12):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 12]) + ",")
    body = "\n".join(lines)
    return f"""/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - the FLAC codec icon, RLZ-compressed GIM. Generated by
 * tools/flac_icon.py: do not edit.
 */
#include "rco_icon.h"

const uint8_t rco_icon_data[RCO_ICON_SLOT_SIZE] = {{
{body}
}};
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--rco", help="your console's music_browser_plugin.rco, to check against")
    ap.add_argument("--png", help="write an 8x preview")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "src",
                                                  "flac_icon_data.c"))
    args = ap.parse_args()

    alpha = draw()
    gim = build_gim(alpha)
    packed = min((rlz.rlz_compress(gim, mode) for mode in (5, 6, 7)), key=len)
    print(f"icon: GIM {len(gim)} bytes, RLZ {len(packed)} of {SLOT_SIZE}")
    if len(packed) > SLOT_SIZE:
        sys.exit("the compressed icon does not fit")
    slot = packed + bytes(SLOT_SIZE - len(packed))
    assert rlz.rlz_decompress(slot, SLOT_UNPACKED) == gim

    if args.rco:
        rco = open(args.rco, "rb").read()
        if len(rco) != RCO_SIZE:
            sys.exit(f"RCO is {len(rco)} bytes, expected {RCO_SIZE}")
        crc = zlib.crc32(rco[SLOT_OFFSET:SLOT_OFFSET + SLOT_SIZE])
        if crc != SLOT_CRC:
            sys.exit(f"RCO slot CRC is {crc:08X}, expected {SLOT_CRC:08X}")
        old = rlz.rlz_decompress(rco[SLOT_OFFSET:SLOT_OFFSET + SLOT_SIZE], SLOT_UNPACKED)
        print(f"RCO: slot holds a {len(old)}-byte GIM, as expected")

    if args.png:
        q = [((a * (LEVELS - 1) + 127) // 255) * 255 // (LEVELS - 1) for a in alpha]
        preview(q, args.png)
    with open(args.out, "w") as f:
        f.write(c_source(slot))
    print(f"wrote {os.path.normpath(args.out)}")


if __name__ == "__main__":
    main()

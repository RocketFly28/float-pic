#!/usr/bin/env python3
"""Generate res/app.ico for FloatPic using only the Python standard library."""
import math
import os
import struct
import zlib

S = 1024  # master render size (4x of 256)


def sd_round_rect(px, py, cx, cy, hw, hh, r):
    qx = abs(px - cx) - (hw - r)
    qy = abs(py - cy) - (hh - r)
    ax = max(qx, 0.0)
    ay = max(qy, 0.0)
    return math.hypot(ax, ay) + min(max(qx, qy), 0.0) - r


def point_in_poly(x, y, poly):
    inside = False
    n = len(poly)
    j = n - 1
    for i in range(n):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if ((yi > y) != (yj > y)) and (x < (xj - xi) * (y - yi) / (yj - yi) + xi):
            inside = not inside
        j = i
    return inside


def smoothstep(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


# Geometry (in 1024 space)
TILE_CX = TILE_CY = 512.0
TILE_HALF = 448.0
TILE_R = 228.0

CARD_CX, CARD_CY = 512.0, 478.0
CARD_HW, CARD_HH, CARD_R = 240.0, 180.0, 48.0

SUN_C, SUN_R = (404.0, 408.0), 44.0
MOUNTAIN = [
    (286.0, 640.0), (286.0, 628.0), (452.0, 458.0), (568.0, 574.0),
    (634.0, 504.0), (738.0, 628.0), (738.0, 640.0),
]


def tile_color(x, y):
    """Diagonal blue -> violet gradient with a soft top-left sheen."""
    t = ((x - 72.0) + (y - 72.0)) / (2.0 * 880.0)
    t = max(0.0, min(1.0, t))
    t = smoothstep(t)
    c0 = (54, 122, 255)
    c1 = (126, 72, 255)
    r = c0[0] + (c1[0] - c0[0]) * t
    g = c0[1] + (c1[1] - c0[1]) * t
    b = c0[2] + (c1[2] - c0[2]) * t
    # gentle highlight toward the upper-left
    k = max(0.0, 1.0 - math.hypot(x - 320.0, y - 250.0) / 620.0)
    r += 26.0 * k
    g += 26.0 * k
    b += 20.0 * k
    return r, g, b


def render_master():
    buf = [0.0] * (S * S * 4)  # premultiplied RGBA
    for y in range(S):
        fy = y + 0.5
        row = y * S * 4
        for x in range(S):
            fx = x + 0.5
            ta = max(0.0, min(1.0, 0.5 - sd_round_rect(fx, fy, TILE_CX, TILE_CY, TILE_HALF, TILE_HALF, TILE_R)))
            if ta <= 0.0:
                continue

            r, g, b = tile_color(fx, fy)

            # soft drop shadow under the photo card
            sd = sd_round_rect(fx, fy, CARD_CX, CARD_CY + 30.0, CARD_HW + 10.0, CARD_HH + 10.0, CARD_R + 12.0)
            sh = smoothstep(1.0 - max(sd, 0.0) / 62.0)
            f = 0.36 * sh
            r *= (1.0 - f)
            g *= (1.0 - f)
            b *= (1.0 - f)

            # photo card
            ca = max(0.0, min(1.0, 0.5 - sd_round_rect(fx, fy, CARD_CX, CARD_CY, CARD_HW, CARD_HH, CARD_R)))
            if ca > 0.0:
                v = max(0.0, min(1.0, (fy - (CARD_CY - CARD_HH)) / (2.0 * CARD_HH)))
                cr = 252.0 + (233.0 - 252.0) * v
                cg = 253.0 + (239.0 - 253.0) * v
                cb = 255.0 + (255.0 - 255.0) * v
                r = r + (cr - r) * ca
                g = g + (cg - g) * ca
                b = b + (cb - b) * ca

                # gradient cut-outs that form a little landscape
                cut = 0.0
                dist = math.hypot(fx - SUN_C[0], fy - SUN_C[1])
                if dist < SUN_R + 1.0:
                    cut = max(0.0, min(1.0, SUN_R - dist + 0.5))
                if cut <= 0.0 and point_in_poly(fx, fy, MOUNTAIN):
                    cut = 1.0
                if cut > 0.0:
                    tr, tg, tb = tile_color(fx, fy)
                    # darken cut-outs slightly for contrast against the bright card
                    tr *= 0.90
                    tg *= 0.90
                    tb *= 0.94
                    k = ca * cut
                    r = r + (tr - r) * k
                    g = g + (tg - g) * k
                    b = b + (tb - b) * k

            # composite onto transparent canvas (premultiplied)
            buf[row + x * 4 + 0] = r * ta
            buf[row + x * 4 + 1] = g * ta
            buf[row + x * 4 + 2] = b * ta
            buf[row + x * 4 + 3] = 255.0 * ta
    return buf


def area_resize(src, s, n):
    """Fractional box filter downscale of premultiplied RGBA float buffer."""
    out = [0.0] * (n * n * 4)
    scale = s / float(n)
    for oy in range(n):
        y0, y1 = oy * scale, (oy + 1) * scale
        iy0, iy1 = int(math.floor(y0)), min(s, int(math.ceil(y1)))
        wy = []
        for sy in range(iy0, iy1):
            wy.append((sy, max(0.0, min(y1, sy + 1.0) - max(y0, sy))))
        for ox in range(n):
            x0, x1 = ox * scale, (ox + 1) * scale
            ix0, ix1 = int(math.floor(x0)), min(s, int(math.ceil(x1)))
            wx = []
            for sx in range(ix0, ix1):
                wx.append((sx, max(0.0, min(x1, sx + 1.0) - max(x0, sx))))
            acc0 = acc1 = acc2 = acc3 = 0.0
            for sy, w_y in wy:
                base = sy * s * 4
                for sx, w_x in wx:
                    w = w_x * w_y
                    i = base + sx * 4
                    acc0 += src[i] * w
                    acc1 += src[i + 1] * w
                    acc2 += src[i + 2] * w
                    acc3 += src[i + 3] * w
            inv = 1.0 / (scale * scale)
            o = (oy * n + ox) * 4
            out[o] = acc0 * inv
            out[o + 1] = acc1 * inv
            out[o + 2] = acc2 * inv
            out[o + 3] = acc3 * inv
    return out


def encode_png(premul, n):
    rows = []
    for y in range(n):
        row = bytearray([0])
        for x in range(n):
            i = (y * n + x) * 4
            a = premul[i + 3]
            if a <= 0.001:
                row += b"\x00\x00\x00\x00"
            else:
                k = 255.0 / a
                row.append(max(0, min(255, int(round(premul[i] * k)))))
                row.append(max(0, min(255, int(round(premul[i + 1] * k)))))
                row.append(max(0, min(255, int(round(premul[i + 2] * k)))))
                row.append(max(0, min(255, int(round(a)))))
        rows.append(bytes(row))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(rows)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def write_ico(path, images):
    count = len(images)
    header = struct.pack("<HHH", 0, 1, count)
    entries = []
    offset = 6 + 16 * count
    for size, png in images:
        w = 0 if size >= 256 else size
        entries.append(struct.pack("<BBBBHHII", w, w, 0, 0, 1, 32, len(png), offset))
        offset += len(png)
    with open(path, "wb") as f:
        f.write(header)
        for e in entries:
            f.write(e)
        for _, png in images:
            f.write(png)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "res", "app.ico")
    master = render_master()
    images = []
    for size in (16, 32, 48, 64, 128, 256):
        small = area_resize(master, S, size)
        images.append((size, encode_png(small, size)))
        if size == 256:
            with open(os.path.join(here, "..", "_test", "icon_256.png"), "wb") as f:
                f.write(images[-1][1])
    write_ico(os.path.normpath(out), images)
    print("wrote", os.path.normpath(out))


if __name__ == "__main__":
    main()

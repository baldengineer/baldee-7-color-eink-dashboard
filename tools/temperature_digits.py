"""Generate the two native-size, one-bit Adafruit GFX fonts for the weather row.

Run with Python 3 from the repository root. Only the generated header is
needed to build the firmware. No font library or font files are required.
"""

from pathlib import Path


# Original digit outlines on a 70-pixel grid. Each contour starts at its
# first point. Subsequent entries are lines or cubic Beziers (two control
# points and the endpoint). The last point connects back to the first.
SIX = [
    [(45, 18), (44, 7, 36, 0, 24, 0), (8, 0, 0, 13, 0, 37),
     (0, 59, 8, 70, 24, 70), (38, 70, 47, 60, 47, 46),
     (47, 33, 39, 24, 27, 24), (21, 24, 16, 26, 13, 30),
     (14, 16, 17, 11, 24, 11), (29, 11, 31, 13, 32, 18)],
    [(24, 35), (30, 35, 34, 39, 34, 47), (34, 55, 30, 59, 24, 59),
     (18, 59, 14, 54, 14, 47), (14, 40, 18, 35, 24, 35)],
]

GLYPHS = {
    "-": [[(0, 37), (26, 37), (26, 48), (0, 48)]],
    "0": [
        [(24, 0), (7, 0, 0, 12, 0, 35), (0, 58, 7, 70, 24, 70),
         (41, 70, 48, 58, 48, 35), (48, 12, 41, 0, 24, 0)],
        [(24, 11), (32, 11, 34, 19, 34, 35), (34, 51, 32, 59, 24, 59),
         (16, 59, 14, 51, 14, 35), (14, 19, 16, 11, 24, 11)],
    ],
    "1": [[(0, 13), (12, 13, 16, 9, 18, 1), (29, 1), (29, 69),
           (15, 69), (15, 22), (0, 22)]],
    "2": [[(0, 24), (0, 8, 9, 0, 24, 0), (37, 0, 46, 8, 46, 20),
           (46, 39, 22, 44, 16, 57), (46, 57), (46, 69), (0, 69),
           (0, 43, 32, 36, 32, 21), (32, 15, 29, 11, 23, 11),
           (16, 11, 14, 16, 14, 24)]],
    "3": [[(1, 21), (1, 8, 10, 0, 23, 0), (36, 0, 45, 7, 45, 18),
           (45, 25, 42, 30, 36, 33), (43, 35, 47, 41, 47, 49),
           (47, 62, 37, 70, 23, 70), (9, 70, 0, 62, 0, 47), (13, 47),
           (13, 55, 17, 59, 23, 59), (29, 59, 33, 55, 33, 49),
           (33, 41, 28, 39, 17, 39), (17, 29), (27, 29, 31, 26, 31, 20),
           (31, 14, 28, 11, 23, 11), (17, 11, 14, 15, 14, 21)]],
    "4": [
        [(0, 43), (26, 1), (40, 1), (40, 43), (47, 43), (47, 54),
         (40, 54), (40, 69), (27, 69), (27, 54), (0, 54)],
        [(11, 43), (27, 17), (27, 43)],
    ],
    "5": [[(1, 39), (6, 1), (44, 1), (44, 13), (16, 13), (14, 27),
           (17, 24, 21, 23, 26, 23), (39, 23, 47, 32, 47, 46),
           (47, 61, 37, 70, 23, 70), (10, 70, 1, 63, 0, 50), (13, 50),
           (14, 56, 17, 59, 23, 59), (30, 59, 33, 54, 33, 46),
           (33, 38, 29, 34, 23, 34), (18, 34, 15, 36, 13, 40)]],
    "6": SIX,
    "7": [[(0, 1), (46, 1), (46, 12), (32, 28, 24, 48, 23, 69),
           (8, 69), (10, 46, 19, 27, 31, 13), (0, 13)]],
    "8": [
        [(24, 0), (11, 0, 2, 7, 2, 18), (2, 25, 5, 30, 11, 33),
         (4, 36, 0, 41, 0, 49), (0, 62, 9, 70, 24, 70),
         (39, 70, 48, 62, 48, 49), (48, 41, 44, 36, 37, 33),
         (43, 30, 46, 25, 46, 18), (46, 7, 37, 0, 24, 0)],
        [(24, 10), (36, 10, 36, 28, 24, 28), (12, 28, 12, 10, 24, 10)],
        [(24, 39), (38, 39, 38, 59, 24, 59), (10, 59, 10, 39, 24, 39)],
    ],
    "9": [[tuple((47 if i % 2 == 0 else 70) - v for i, v in enumerate(point))
           for point in contour] for contour in SIX],
}


def edges(contour):
    x, y = contour[0]
    for point in contour[1:] + contour[:1]:
        if len(point) == 2:
            yield x, y, *point
            x, y = point
            continue
        a, b, c, d, end_x, end_y = point
        start_x, start_y = x, y
        for step in range(1, 33):
            t = step / 32
            u = 1 - t
            nx = u**3 * start_x + 3*u*u*t*a + 3*u*t*t*c + t**3 * end_x
            ny = u**3 * start_y + 3*u*u*t*b + 3*u*t*t*d + t**3 * end_y
            yield x, y, nx, ny
            x, y = nx, ny


def rasterize(contours, height):
    # Fill between pairs of crossings at the center of each pixel row.
    lines = [line for contour in contours for line in edges(contour)]
    ink = set()
    for row in range(height):
        y = (row + 0.5) * 70 / height
        xs = sorted((a + (y-b)*(c-a)/(d-b)) * height / 70 for a, b, c, d in lines
                    if (b <= y < d) or (d <= y < b))
        assert len(xs) % 2 == 0
        for x1, x2 in zip(xs[::2], xs[1::2]):
            ink.update((x, row) for x in range(round(x1), round(x2)))
    return ink


def font(name, height):
    bitmap, metrics = [], []
    for code in range(ord("-"), ord("9") + 1):
        char = chr(code)
        if char not in GLYPHS:
            metrics.append("    {0, 0, 0, 0, 0, 0},")
            continue
        pixels = rasterize(GLYPHS[char], height)
        xs, ys = zip(*pixels)
        left, top = min(xs), min(ys)
        w, h = max(xs) - left + 1, max(ys) - top + 1
        advance = round((32 if char == "-" else 52) * height / 70)
        x_offset = (advance - w) // 2
        metrics.append(f"    {{{len(bitmap)}, {w}, {h}, {advance}, {x_offset}, {top-height+2}}},  // {char}")
        start = len(bitmap)
        bitmap.extend([0] * ((w*h + 7) // 8))
        for x, y in pixels:
            bit = (y-top)*w + x-left
            bitmap[start + bit//8] |= 0x80 >> (bit % 8)
    lines = [f"const uint8_t {name}Bits[] PROGMEM = {{"]
    for i in range(0, len(bitmap), 16):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in bitmap[i:i+16]) + ",")
    lines += ["};", f"const GFXglyph {name}Glyphs[] PROGMEM = {{", *metrics, "};",
              f"const GFXfont {name} PROGMEM = {{",
              f"    (uint8_t*){name}Bits, (GFXglyph*){name}Glyphs, '-', '9', {height + 4}}};"]
    return "\n".join(lines)


if __name__ == "__main__":
    output = Path(__file__).resolve().parents[1] / "firmware/HAeInk/TemperatureDigits.h"
    output.write_text(
        "#pragma once\n\n// Generated by tools/temperature_digits.py. Only '-' and 0-9 are drawn.\n"
        "#include <Adafruit_GFX.h>\n\nnamespace dashboard {\n\n"
        + font("weatherDigits", 70) + "\n\n" + font("compactDigits", 50)
        + "\n\n}  // namespace dashboard\n", encoding="ascii", newline="\n")

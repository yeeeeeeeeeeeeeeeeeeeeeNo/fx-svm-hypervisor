"""Generates src/fx_theme_assets.h for the UEFI GOP boot menu.
Pre-bakes:
1. The 3 Wallhaven wallpapers (7jmooo, yqwmod, mlrdwk) at native 1920x1080 full RGB color,
   encoded with a 256-entry 24-bit RGB palette + fast byte-RLE stream (~1.62 MB total for all 3).
2. Supersampled 8-bit alpha masks for the Windows and Arch Linux logos (54x54 and 56x56).
3. Anti-aliased 8-bit alpha masks for the "Windows" and "Arch Linux" labels.
"""
import math
import pathlib
import re
from PIL import Image, ImageDraw, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[1]
WALL_DIR = ROOT / "wallpapers"
OUT_HDR = ROOT / "src" / "fx_theme_assets.h"

BG_W = 1920
BG_H = 1080


def rle_compress(data: bytes) -> bytes:
    # token < 128: literal run of (token + 1) bytes
    # token >= 128: repeat next byte (token - 128 + 3) times
    out = bytearray()
    n = len(data)
    i = 0
    lit_start = 0

    def flush_lits(end: int):
        nonlocal lit_start
        while lit_start < end:
            chunk = min(128, end - lit_start)
            out.append(chunk - 1)
            out.extend(data[lit_start:lit_start + chunk])
            lit_start += chunk

    while i < n:
        b = data[i]
        run = 1
        max_run = min(130, n - i)
        while run < max_run and data[i + run] == b:
            run += 1
        if run >= 3:
            flush_lits(i)
            out.append(128 + (run - 3))
            out.append(b)
            i += run
            lit_start = i
        else:
            i += 1
    flush_lits(n)
    return bytes(out)


def process_wallpaper(path: pathlib.Path):
    img = Image.open(path).convert("RGB")
    src_w, src_h = img.size
    target_aspect = BG_W / BG_H
    src_aspect = src_w / src_h
    if src_aspect > target_aspect:
        new_w = int(round(src_h * target_aspect))
        left = (src_w - new_w) // 2
        img = img.crop((left, 0, left + new_w, src_h))
    else:
        new_h = int(round(src_w / target_aspect))
        top = (src_h - new_h) // 2
        img = img.crop((0, top, src_w, top + new_h))

    img = img.resize((BG_W, BG_H), Image.Resampling.LANCZOS)

    # Apply subtle radial vignette in full RGB color so center cards pop cleanly
    px = img.load()
    cx = (BG_W - 1) * 0.5
    cy = (BG_H - 1) * 0.5
    inv_max_r2 = 1.0 / (cx * cx + cy * cy)
    for y in range(BG_H):
        dy2 = (y - cy) * (y - cy)
        for x in range(BG_W):
            r2 = ((x - cx) * (x - cx) + dy2) * inv_max_r2
            # Gentle dark vignette: 0.90 at center -> 0.45 at corners
            scale = 0.90 - 0.45 * min(1.0, r2)
            r, g, b = px[x, y]
            px[x, y] = (int(r * scale), int(g * scale), int(b * scale))

    q = img.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    raw_pal = q.getpalette()[:256 * 3]
    if len(raw_pal) < 256 * 3:
        raw_pal.extend([0] * (256 * 3 - len(raw_pal)))
    # Pack palette as BGRX (4 bytes per entry, matching EFI_GRAPHICS_OUTPUT_BLT_PIXEL)
    pal_bgrx = bytearray(256 * 4)
    for i in range(256):
        r = raw_pal[i * 3 + 0]
        g = raw_pal[i * 3 + 1]
        b = raw_pal[i * 3 + 2]
        pal_bgrx[i * 4 + 0] = b
        pal_bgrx[i * 4 + 1] = g
        pal_bgrx[i * 4 + 2] = r
        pal_bgrx[i * 4 + 3] = 0

    compressed = rle_compress(q.tobytes())
    return bytes(pal_bgrx), compressed


def render_windows_icon(size: int) -> bytes:
    ss = 8
    W = size * ss
    scale = W / 88.0
    img = Image.new("L", (W, W), 0)
    draw = ImageDraw.Draw(img)

    p1 = [(0, 12.402), (35.687, 7.542), (35.703, 41.965), (0.033, 42.168)]
    p2 = [(35.67, 45.931), (35.698, 80.384), (0.028, 75.48), (0.026, 45.7)]
    p3 = [(39.996, 6.906), (87.314, 0.0), (87.314, 41.527), (39.996, 41.903)]
    p4 = [(87.325, 46.255), (87.314, 87.595), (39.996, 80.917), (39.930, 46.178)]

    for poly in (p1, p2, p3, p4):
        scaled = [(x * scale, y * scale) for x, y in poly]
        draw.polygon(scaled, fill=255)

    out_img = img.resize((size, size), Image.Resampling.LANCZOS)
    return out_img.tobytes()


def cubic_bezier(p0, p1, p2, p3, steps=24):
    pts = []
    for i in range(1, steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = (mt**3)*p0[0] + 3*(mt**2)*t*p1[0] + 3*mt*(t**2)*p2[0] + (t**3)*p3[0]
        y = (mt**3)*p0[1] + 3*(mt**2)*t*p1[1] + 3*mt*(t**2)*p2[1] + (t**3)*p3[1]
        pts.append((x, y))
    return pts


def parse_svg_path(d: str):
    tokens = re.findall(r"[A-Za-z]|[-+]?\d*\.?\d+", d)
    i = 0
    cx, cy = 0.0, 0.0
    sx, sy = 0.0, 0.0
    poly = []
    cmd = ""
    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
        if cmd == "M":
            cx, cy = float(tokens[i]), float(tokens[i + 1])
            sx, sy = cx, cy
            poly.append((cx, cy))
            i += 2
            cmd = "L"
        elif cmd == "L":
            cx, cy = float(tokens[i]), float(tokens[i + 1])
            poly.append((cx, cy))
            i += 2
        elif cmd == "l":
            cx += float(tokens[i])
            cy += float(tokens[i + 1])
            poly.append((cx, cy))
            i += 2
        elif cmd == "C":
            x1, y1 = float(tokens[i]), float(tokens[i + 1])
            x2, y2 = float(tokens[i + 2]), float(tokens[i + 3])
            x3, y3 = float(tokens[i + 4]), float(tokens[i + 5])
            poly.extend(cubic_bezier((cx, cy), (x1, y1), (x2, y2), (x3, y3)))
            cx, cy = x3, y3
            i += 6
        elif cmd == "c":
            x1, y1 = cx + float(tokens[i]), cy + float(tokens[i + 1])
            x2, y2 = cx + float(tokens[i + 2]), cy + float(tokens[i + 3])
            x3, y3 = cx + float(tokens[i + 4]), cy + float(tokens[i + 5])
            poly.extend(cubic_bezier((cx, cy), (x1, y1), (x2, y2), (x3, y3)))
            cx, cy = x3, y3
            i += 6
        elif cmd in ("z", "Z"):
            poly.append((sx, sy))
        else:
            raise ValueError(f"Unsupported SVG command: {cmd}")
    return poly


def render_arch_icon(size: int) -> bytes:
    arch_d = (
        "M127.992 0C116.613 27.855 109.72 46.065 97.105 73.11c7.742 8.215 17.258 17.78 32.658 28.613"
        "-16.572-6.82-27.882-13.666-36.322-20.77C77.31 114.614 52.008 162.772 0 256c40.387-23.33 "
        "71.755-37.717 100.903-43.208-1.252-5.385-1.962-11.21-1.912-17.298l.048-1.31c.642-25.875 "
        "14.11-45.747 30.043-44.397 15.933 1.35 28.318 23.408 27.675 49.283-.12 4.872-.672 9.55-1.602 "
        "13.938 28.832 5.643 59.897 19.98 99.845 43.092-7.878-14.487-14.918-27.547-21.613-39.96-10.57"
        "-8.192-21.588-18.855-44.063-30.378 15.447 4.015 26.51 8.647 35.145 13.837C156.453 72.81 "
        "151.01 56.518 127.992 0z"
    )
    poly = parse_svg_path(arch_d)
    ss = 8
    W = size * ss
    scale = W / 256.0
    img = Image.new("L", (W, W), 0)
    draw = ImageDraw.Draw(img)
    scaled = [(x * scale, y * scale) for x, y in poly]
    draw.polygon(scaled, fill=255)
    out_img = img.resize((size, size), Image.Resampling.LANCZOS)
    return out_img.tobytes()


def render_label(text: str, box_w: int = 120, box_h: int = 22) -> bytes:
    ss = 4
    W, H = box_w * ss, box_h * ss
    img = Image.new("L", (W, H), 0)
    draw = ImageDraw.Draw(img)
    font_paths = [
        r"C:\Windows\Fonts\seguisb.ttf",
        r"C:\Windows\Fonts\segoeui.ttf",
        r"C:\Windows\Fonts\arial.ttf",
    ]
    font = None
    for fp in font_paths:
        if pathlib.Path(fp).exists():
            font = ImageFont.truetype(fp, 14 * ss)
            break
    if font is None:
        font = ImageFont.load_default()

    bbox = draw.textbbox((0, 0), text, font=font)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    tx = (W - tw) // 2 - bbox[0]
    ty = (H - th) // 2 - bbox[1]
    draw.text((tx, ty), text, fill=255, font=font)
    out_img = img.resize((box_w, box_h), Image.Resampling.LANCZOS)
    return out_img.tobytes()


def format_c_array(name: str, data: bytes) -> str:
    lines = [f"static const UINT8 {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 32):
        chunk = data[i:i + 32]
        lines.append("    " + ",".join(str(b) for b in chunk) + ",")
    lines.append("};")
    return "\n".join(lines)


def main():
    pal0, rle0 = process_wallpaper(WALL_DIR / "7jmooo.png")
    pal1, rle1 = process_wallpaper(WALL_DIR / "yqwmod.jpg")
    pal2, rle2 = process_wallpaper(WALL_DIR / "mlrdwk.jpg")

    win_54 = render_windows_icon(54)
    win_56 = render_windows_icon(56)
    arch_54 = render_arch_icon(54)
    arch_56 = render_arch_icon(56)

    lbl_win = render_label("Windows", 120, 22)
    lbl_arch = render_label("Arch Linux", 120, 22)

    parts = [
        "// Auto-generated by tools/gen_gop_assets.py - DO NOT EDIT",
        "#pragma once",
        "#include \"efi.h\"",
        f"#define FX_BG_W {BG_W}u",
        f"#define FX_BG_H {BG_H}u",
        "#define FX_ICON_IDLE_SZ 54u",
        "#define FX_ICON_ACT_SZ  56u",
        "#define FX_LBL_W 120u",
        "#define FX_LBL_H 22u",
        "",
        format_c_array("g_fx_pal_7jmooo", pal0),
        format_c_array("g_fx_rle_7jmooo", rle0),
        format_c_array("g_fx_pal_yqwmod", pal1),
        format_c_array("g_fx_rle_yqwmod", rle1),
        format_c_array("g_fx_pal_mlrdwk", pal2),
        format_c_array("g_fx_rle_mlrdwk", rle2),
        "",
        format_c_array("g_fx_icon_win_54", win_54),
        format_c_array("g_fx_icon_win_56", win_56),
        format_c_array("g_fx_icon_arch_54", arch_54),
        format_c_array("g_fx_icon_arch_56", arch_56),
        "",
        format_c_array("g_fx_lbl_win", lbl_win),
        format_c_array("g_fx_lbl_arch", lbl_arch),
        "",
    ]
    OUT_HDR.write_text("\n".join(parts), encoding="utf-8")
    print(f"Generated {OUT_HDR} (RLE sizes: {len(rle0)}, {len(rle1)}, {len(rle2)} bytes)")


if __name__ == "__main__":
    main()

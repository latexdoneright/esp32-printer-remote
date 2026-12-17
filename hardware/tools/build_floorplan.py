# -*- coding: utf-8 -*-
"""从 placement.csv 生成按比例的板框平面图（SVG + PNG）。

坐标约定：原点在板左下角，X 向右，Y 向上，单位 mm（60fps 之外无缩放）。
立创EDA 画布若 Y 向下，用 y_down = 70 - y 换算。
"""
import csv
import os

from PIL import Image, ImageDraw, ImageFont

HW = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLACEMENT = os.path.join(HW, "placement.csv")
SVG_OUT = os.path.join(HW, "pcb-floorplan.svg")
PNG_OUT = os.path.join(HW, "preview-floorplan.png")

W_MM, H_MM = 100.0, 70.0
SCALE = 9.0            # px per mm
MARGIN = 60            # px
W_PX = int(W_MM * SCALE) + MARGIN * 2
H_PX = int(H_MM * SCALE) + MARGIN * 2


DEFAULT_SIZE = (1.0, 0.5)
SMALL_TP = {"TP6", "TP7", "TP8", "TP9", "TP10"}


def size_of(ref, part):
    if ref in SMALL_TP:
        return (0.5, 0.5)
    return SIZE.get(part, DEFAULT_SIZE)

def mm2px(x, y):
    """mm（Y 向上）→ 像素（Y 向下）。"""
    return MARGIN + x * SCALE, MARGIN + (H_MM - y) * SCALE


def load_rows():
    with open(PLACEMENT, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


ZONE_COLORS = {
    "电源入口": (255, 244, 230),
    "Buck 5V": (233, 247, 239),
    "3.3V LDO": (233, 247, 239),
    "烧录/日志": (255, 248, 225),
    "主控": (232, 241, 255),
    "主控供电": (232, 241, 255),
    "打印机口": (253, 236, 234),
    "人机": (245, 245, 245),
    "电池采样": (245, 245, 245),
    "测试点": (248, 249, 250),
    "机械": (230, 230, 230),
}
STROKE = {
    "电源入口": (230, 126, 34),
    "Buck 5V": (39, 174, 96),
    "3.3V LDO": (39, 174, 96),
    "烧录/日志": (201, 162, 39),
    "主控": (44, 90, 160),
    "主控供电": (44, 90, 160),
    "打印机口": (192, 57, 43),
    "人机": (150, 150, 150),
    "电池采样": (150, 150, 150),
    "测试点": (170, 180, 190),
    "机械": (120, 120, 120),
}
# 器件外形估算（mm）：宽 x 高
SIZE = {
    "DevKitC 插座 69x25.4": (69, 25.4),
    "DC-005 座": (9, 11), "保险丝 1206": (3.2, 1.6), "AO4407A": (5, 4),
    "BZT52C12": (2.8, 1.8), "SMBJ13CA": (4.6, 3.6),
    "MP2315GJ-Z": (3, 3), "10µH 电感": (6.6, 5.4),
    "10µF/25V": (3.2, 1.6), "22µF/10V": (3.2, 1.6), "100µF/10V": (3.2, 1.6),
    "10µF/10V": (2, 1.25), "1µF": (1.6, 0.8), "0.1µF": (1.6, 0.8),
    "10nF": (1, 0.5), "100pF": (1, 0.5),
    "AMS1117-3.3": (4.5, 2.5), "CH340C": (10, 3.9),
    "USB-C": (9, 7.5), "USB-A 立式 180°": (12.8, 7), "USBLC6-2SC6": (3, 1.6),
    "SS14": (4.3, 2.6), "S8050": (3, 1.3),
    "轻触 BOOT": (3.9, 3.0), "轻触 RST": (3.9, 3.0),
    "LED 红 0805": (2, 1.25), "LED 绿 0805": (2, 1.25),
    "测试点 12V": (3.8, 2.0), "测试点 5V": (3.8, 2.0), "测试点 3V3": (3.8, 2.0),
    "测试点 GND": (3.8, 2.0), "测试点 JP1_OUT": (3.8, 2.0),
    "安装孔 M3": (3.2, 3.2), "0Ω 0805": (2, 1.25), "HDR 1x8": (20.3, 2.54),
}


def compute_boxes(rows):
    out = []
    for r in rows:
        ref = r["RefDes"].strip()
        part = r["Part / Value"].strip()
        w, h = size_of(ref, part)
        x, y = float(r["X_mm"]), float(r["Y_mm"])
        rot = int(float(r["Rot"]))
        if rot in (90, 270):
            w, h = h, w
        out.append({
            "ref": r["RefDes"],
            "part": part,
            "zone": r["Zone"],
            "x": x, "y": y, "w": w, "h": h,
            "note": r["Notes"],
        })
    return out


def draw_png(boxes):
    img = Image.new("RGB", (W_PX, H_PX), "white")
    d = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 11)
        font_small = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 9)
        font_title = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 16)
        font_latin = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 10)
    except Exception:
        font = font_small = font_title = font_latin = ImageFont.load_default()

    # 板框
    x0, y0 = mm2px(0, H_MM)
    x1, y1 = mm2px(W_MM, 0)
    d.rectangle([x0, y0, x1, y1], fill=(250, 253, 250), outline=(46, 125, 50), width=3)

    # 10mm 网格
    for gx in range(0, int(W_MM) + 1, 10):
        px, _ = mm2px(gx, 0)
        d.line([(px, y0), (px, y1)], fill=(228, 235, 228), width=1)
        d.text((px - 8, y0 - 16), str(gx), font=font_latin, fill=(120, 130, 120))
    for gy in range(0, int(H_MM) + 1, 10):
        _, py = mm2px(0, gy)
        d.line([(x0, py), (x1, py)], fill=(228, 235, 228), width=1)
        d.text((x0 - 24, py - 6), str(gy), font=font_latin, fill=(120, 130, 120))

    # 天线净空区：插座左端（x=12.5）向外 15mm，y 4.8..30.2
    kx0, ky0 = mm2px(0, 29.2)
    kx1, ky1 = mm2px(15, 3.8)
    overlay = img.copy()
    od = ImageDraw.Draw(overlay)
    for k in range(-int(ky1 - ky0), int(kx1 - kx0), 10):
        od.line([(kx0 + k, ky0), (kx0 + k + (ky1 - ky0), ky1)], fill=(240, 190, 190), width=1)
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).rectangle([kx0, ky0, kx1, ky1], fill=255)
    img.paste(overlay, (0, 0), mask)
    d.rectangle([kx0, ky0, kx1, ky1], outline=(200, 90, 90), width=2)
    d.text((kx0 + 6, ky0 + 14), "ANTENNA KEEPOUT", font=font_small, fill=(170, 60, 60))

    # 器件
    for b in boxes:
        bx0, by0 = mm2px(b["x"] - b["w"] / 2, b["y"] + b["h"] / 2)
        bx1, by1 = mm2px(b["x"] + b["w"] / 2, b["y"] - b["h"] / 2)
        fill = ZONE_COLORS.get(b["zone"], (245, 245, 245))
        stroke = STROKE.get(b["zone"], (120, 120, 120))
        if b["part"] == "安装孔 M3":
            d.ellipse([bx0, by0, bx1, by1], outline=stroke, width=2, fill=(235, 235, 235))
        else:
            d.rectangle([bx0, by0, bx1, by1], fill=fill, outline=stroke, width=2)
        small = (b["w"] < 2.2) or (b["h"] < 2.2)
        f = font_small if small else font
        label = b["ref"]
        tw = d.textlength(label, font=f)
        tx = (bx0 + bx1) / 2 - tw / 2
        ty = (by0 - 12) if small else ((by0 + by1) / 2 - 7)
        d.text((tx, ty), label, font=f, fill=(30, 40, 50))

    # USB 差分走向：J2 → D2 → R → U1
    pts = [mm2px(86, 30), mm2px(80, 30), mm2px(76, 33), mm2px(70.8, 33)]
    d.line(pts, fill=(192, 57, 43), width=3)
    d.text((mm2px(84, 26)[0], mm2px(84, 26)[1]), "D+/D- 90Ω", font=font_small, fill=(192, 57, 43))

    # 12V 主干：J1 → F1 → Q1 → U2
    p12 = [mm2px(14, 54), mm2px(18, 56), mm2px(24, 56), mm2px(35, 56)]
    d.line(p12, fill=(230, 126, 34), width=3)
    d.text((mm2px(26, 60)[0], mm2px(26, 60)[1]), "12V 干线", font=font_small, fill=(200, 110, 20))

    d.text((MARGIN, 18), "PrintBridge-S3 布局平面图（100 × 70 mm，原点左下，Y 向上）",
           font=font_title, fill=(30, 45, 60))

    img.save(PNG_OUT)
    print("saved:", PNG_OUT)


def draw_svg(boxes):
    parts = []
    parts.append(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W_PX}" height="{H_PX}" '
        f'viewBox="0 0 {W_PX} {H_PX}" font-family="Segoe UI, Microsoft YaHei, Arial, sans-serif">')
    parts.append(f'<rect width="{W_PX}" height="{H_PX}" fill="#ffffff"/>')
    parts.append(f'<text x="{MARGIN}" y="26" font-size="16" font-weight="700" fill="#1e2d3c">'
                 'PrintBridge-S3 布局平面图（100 × 70 mm，原点左下，Y 向上）</text>')

    x0, y0 = mm2px(0, H_MM)
    x1, y1 = mm2px(W_MM, 0)
    parts.append(f'<rect x="{x0}" y="{y0}" width="{x1-x0}" height="{y1-y0}" '
                 'fill="#fafdfa" stroke="#2e7d32" stroke-width="3"/>')

    for gx in range(0, int(W_MM) + 1, 10):
        px, _ = mm2px(gx, 0)
        parts.append(f'<line x1="{px}" y1="{y0}" x2="{px}" y2="{y1}" stroke="#e4ebe4"/>')
        parts.append(f'<text x="{px-6}" y="{y0-14}" font-size="9" fill="#7a867a">{gx}</text>')
    for gy in range(0, int(H_MM) + 1, 10):
        _, py = mm2px(0, gy)
        parts.append(f'<line x1="{x0}" y1="{py}" x2="{x1}" y2="{py}" stroke="#e4ebe4"/>')
        parts.append(f'<text x="{x0-22}" y="{py+3}" font-size="9" fill="#7a867a">{gy}</text>')

    kx0, ky0 = mm2px(0, 29.2)
    kx1, ky1 = mm2px(15, 3.8)
    parts.append(f'<rect x="{kx0}" y="{ky0}" width="{kx1-kx0}" height="{ky1-ky0}" '
                 'fill="#fdeceb" stroke="#c0504a" stroke-dasharray="6 4"/>')
    parts.append(f'<text x="{kx0+8}" y="{ky0+16}" font-size="11" font-weight="700" fill="#a03b36">'
                 'ANTENNA KEEPOUT 15mm（不铺铜/不走线/不放电池）</text>')

    for b in boxes:
        bx0, by0 = mm2px(b["x"] - b["w"] / 2, b["y"] + b["h"] / 2)
        bx1, by1 = mm2px(b["x"] + b["w"] / 2, b["y"] - b["h"] / 2)
        fill = "#%02x%02x%02x" % ZONE_COLORS.get(b["zone"], (245, 245, 245))
        stroke = "#%02x%02x%02x" % STROKE.get(b["zone"], (120, 120, 120))
        if b["part"] == "安装孔 M3":
            cx, cy = (bx0 + bx1) / 2, (by0 + by1) / 2
            r = abs(bx1 - bx0) / 2
            parts.append(f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r:.1f}" fill="#ebebeb" stroke="{stroke}" stroke-width="2"/>')
        else:
            parts.append(f'<rect x="{bx0:.1f}" y="{by0:.1f}" width="{bx1-bx0:.1f}" height="{by1-by0:.1f}" '
                         f'fill="{fill}" stroke="{stroke}" stroke-width="2"/>')
        parts.append(f'<text x="{(bx0+bx1)/2:.1f}" y="{(by0+by1)/2+4:.1f}" font-size="11" '
                     f'font-weight="700" fill="#1e2833" text-anchor="middle">{b["ref"]}</text>')

    p12 = [mm2px(14, 54), mm2px(18, 56), mm2px(24, 56), mm2px(35, 56)]
    parts.append('<polyline points="' + " ".join(f"{x:.1f},{y:.1f}" for x, y in p12) +
                 '" fill="none" stroke="#e67e22" stroke-width="3"/>')
    parts.append(f'<text x="{mm2px(24,60)[0]:.1f}" y="{mm2px(24,60)[1]:.1f}" font-size="10" fill="#c86e14">12V 干线</text>')

    pdx = [mm2px(86, 30), mm2px(80, 30), mm2px(76, 33), mm2px(70.8, 33)]
    parts.append('<polyline points="' + " ".join(f"{x:.1f},{y:.1f}" for x, y in pdx) +
                 '" fill="none" stroke="#c0392b" stroke-width="3"/>')
    parts.append(f'<text x="{mm2px(80,26)[0]:.1f}" y="{mm2px(80,26)[1]:.1f}" font-size="10" fill="#a03328">D+/D- 90Ω</text>')

    parts.append('</svg>')
    with open(SVG_OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(parts))
    print("saved:", SVG_OUT)


def main():
    rows = load_rows()
    boxes = compute_boxes(rows)
    draw_svg(boxes)
    draw_png(boxes)
    print("components:", len(boxes))


if __name__ == "__main__":
    main()

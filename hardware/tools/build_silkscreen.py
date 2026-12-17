# -*- coding: utf-8 -*-
"""生成丝印清单（silkscreen.csv）+ 丝印预览（SVG/PNG）。

数据源：placement.csv（器件坐标）。标注位置用相对偏移给出，便于微调。
坐标约定：原点左下角，X 向右，Y 向上，单位 mm。
"""
import csv
import os

from PIL import Image, ImageDraw, ImageFont

HW = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLACEMENT = os.path.join(HW, "placement.csv")
CSV_OUT = os.path.join(HW, "silkscreen.csv")
SVG_OUT = os.path.join(HW, "silkscreen.svg")
PNG_OUT = os.path.join(HW, "preview-silkscreen.png")

W_MM, H_MM = 100.0, 70.0
SCALE = 12.0
MARGIN = 70
W_PX = int(W_MM * SCALE) + MARGIN * 2
H_PX = int(H_MM * SCALE) + MARGIN * 2

# 位号标注：ref -> (文字, dx, dy, 字号mm, 备注)
LABELS = {
    "U1": ("U1 ESP32-S3", 0, 11.5, 1.4, "模块位号；pin1 圆点在左上角"),
    "J1": ("J1 12V IN", 0, 8.2, 1.4, "中心针为正极"),
    "F1": ("F1 2A", 0, 2.2, 1.0, ""),
    "Q1": ("Q1", 0, 3.6, 1.0, "P-MOS"),
    "DZ1": ("DZ1", 0, 2.0, 0.9, ""),
    "D1": ("D1", 0, 2.6, 0.9, "TVS"),
    "U2": ("U2 MP2315GJ", 0, 3.6, 1.1, "TSOT23-8 Buck 5V"),
    "C1": ("C1", -1.6, 0, 0.8, ""),
    "C2": ("C2", -1.6, 0, 0.8, ""),
    "L1": ("L1 10uH", 0, 4.6, 1.1, "开关节点区"),
    "C3": ("C3", 1.6, 0, 0.8, ""),
    "C4": ("C4", 1.6, 0, 0.8, ""),
    "U3": ("U3 3V3", 0, 3.0, 1.2, "AMS1117"),
    "C5": ("C5", 1.4, 0, 0.8, ""),
    "C6": ("C6", 1.4, 0, 0.8, ""),
    "U4": ("U4 CH340C", 0, 3.4, 1.2, "烧录/日志"),
    "Q2": ("Q2", 0, 2.0, 0.9, ""),
    "Q3": ("Q3", 0, 2.0, 0.9, ""),
    "JP2": ("JP2", 0, 2.2, 1.0, "USB-C VBUS 隔离，默认贴"),
    "J3": ("J3 烧录", 0, -5.8, 1.2, "USB-C 数据口"),
    "JP1": ("JP1 空", -4.5, 0, 1.0, "默认不贴"),
    "JP3": ("JP3 贴0R", -5.2, 0, 1.0, "默认贴 0Ω"),
    "J2": ("J2 打印机口", 0, 8.4, 1.4, "USB-A 母座，开口朝右"),
    "D2": ("D2", 0, 2.0, 0.9, "ESD"),
    "R_DM": ("R_DM", -1.2, 1.8, 0.8, ""),
    "R_DP": ("R_DP", -1.2, 1.8, 0.8, ""),
    "SW1": ("SW1 BOOT", 0, 4.2, 1.2, "按住进下载模式"),
    "SW2": ("SW2 RST", 0, 4.2, 1.2, "复位"),
    "LED1": ("LED1", 0, 2.0, 0.9, "电源指示，极性见阴极标记"),
    "LED2": ("LED2", 0, 2.0, 0.9, "状态灯 GPIO2"),
    "R_BAT1": ("R_BAT1", 0, 1.8, 0.8, "12V 分压"),
    "R_BAT2": ("R_BAT2", 0, 1.8, 0.8, "10k 下臂"),
    "TP1": ("12V", 0, 2.4, 1.1, "测试点"),
    "TP2": ("5V", 0, 2.4, 1.1, "测试点"),
    "TP3": ("3V3", 0, 2.4, 1.1, "测试点（板级）"),
    "TP4": ("GND", 0, 2.4, 1.1, "测试点"),
    "TP5": ("3V3", 0, 2.4, 1.1, "测试点（模组输出）"),
    "MH1": ("M3", 2.6, 0, 0.9, ""),
    "MH2": ("M3", -2.6, 0, 0.9, ""),
    "MH3": ("M3", 2.6, 0, 0.9, ""),
    "MH4": ("M3", -2.6, 0, 0.9, ""),
}

# 功能标注 / 警告：文字, X, Y, 字号mm, 层, 备注
SPECIAL = [
    ("12V 电池输入 中心+", 22, 68.5, 1.2, "TOP", "顶部标注，避开安装孔"),
    ("USB-C 烧录/日志", 84, 55.0, 1.2, "TOP", "U4/J3 区域"),
    ("JP3 贴 / JP1 空·二选一", 47, 48.5, 1.1, "TOP", "跳线警告，必须可见"),
    ("BOOT", 14, 6.6, 1.1, "TOP", "SW1 旁"),
    ("RST", 21, 6.6, 1.1, "TOP", "SW2 旁"),
    ("天线净空区 禁铺铜/走线", 60, 4.2, 1.1, "TOP", "净空区下方，仅文字"),
    ("电池 12V 1500mAh", 26, 34.0, 1.1, "TOP", "J6 右侧"),
    ("板号 PB-S3 v1.0", 52, 66.0, 1.2, "TOP", "板中央上方"),
    ("打印数据 TCP 9100", 74, 45.5, 1.0, "TOP", "说明用途"),
    ("天线朝下", 58, 20.0, 1.0, "TOP", "模块天线方向"),
]


def mm2px(x, y):
    return MARGIN + x * SCALE, MARGIN + (H_MM - y) * SCALE


def load_placement():
    with open(PLACEMENT, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def build_rows():
    rows = []
    for r in load_placement():
        ref = r["RefDes"]
        if ref not in LABELS:
            continue
        text, dx, dy, size, note = LABELS[ref]
        x = float(r["X_mm"]) + dx
        y = float(r["Y_mm"]) + dy
        rows.append({
            "RefDes": ref, "Text": text,
            "X_mm": f"{x:g}", "Y_mm": f"{y:g}",
            "Size_mm": f"{size:g}", "Layer": "TOP",
            "Note": note,
        })
    for text, x, y, size, layer, note in SPECIAL:
        rows.append({
            "RefDes": "—", "Text": text,
            "X_mm": f"{x:g}", "Y_mm": f"{y:g}",
            "Size_mm": f"{size:g}", "Layer": layer,
            "Note": note,
        })
    return rows


def write_csv(rows):
    head = ["RefDes", "Text", "X_mm", "Y_mm", "Size_mm", "Layer", "Note"]
    with open(CSV_OUT, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.DictWriter(f, fieldnames=head, lineterminator="\r\n")
        w.writeheader()
        w.writerows(rows)
    print("saved:", CSV_OUT, "rows:", len(rows))


def text_anchor_offset(d, text, font, size_mm, align):
    tw = d.textlength(text, font=font)
    if align == "center":
        return tw / 2
    return 0


def draw_png(rows, boxes):
    img = Image.new("RGB", (W_PX, H_PX), "white")
    d = ImageDraw.Draw(img)
    try:
        font_title = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 18)
        font_latin = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 11)
    except Exception:
        font_title = font_latin = ImageFont.load_default()

    x0, y0 = mm2px(0, H_MM)
    x1, y1 = mm2px(W_MM, 0)
    d.rectangle([x0, y0, x1, y1], outline=(40, 40, 40), width=2)

    for gx in range(0, int(W_MM) + 1, 10):
        px, _ = mm2px(gx, 0)
        d.line([(px, y0), (px, y1)], fill=(232, 232, 232))
        d.text((px - 6, y0 - 15), str(gx), font=font_latin, fill=(150, 150, 150))
    for gy in range(0, int(H_MM) + 1, 10):
        _, py = mm2px(0, gy)
        d.line([(x0, py), (x1, py)], fill=(232, 232, 232))
        d.text((x0 - 22, py - 5), str(gy), font=font_latin, fill=(150, 150, 150))

    # 器件外形（浅灰，模拟丝印外框）
    for b in boxes:
        bx0, by0 = mm2px(b["x"] - b["w"] / 2, b["y"] + b["h"] / 2)
        bx1, by1 = mm2px(b["x"] + b["w"] / 2, b["y"] - b["h"] / 2)
        if b["part"] == "安装孔 M3":
            d.ellipse([bx0, by0, bx1, by1], outline=(120, 120, 120), width=2)
        else:
            d.rectangle([bx0, by0, bx1, by1], outline=(190, 190, 190), width=1)
        if b["ref"] in ("U1",):
            d.rectangle([bx0, by0, bx1, by1], outline=(120, 120, 120), width=2)
            # pin1 圆点
            d.ellipse([bx0 + 4, by0 + 4, bx0 + 12, by0 + 12], outline=(80, 80, 80), width=2)

    # 丝印文字
    for r in rows:
        size_mm = float(r["Size_mm"])
        px_size = max(9, int(size_mm * SCALE * 0.92))
        try:
            font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", px_size)
        except Exception:
            font = ImageFont.load_default()
        cx, cy = mm2px(float(r["X_mm"]), float(r["Y_mm"]))
        tw = d.textlength(r["Text"], font=font)
        d.text((cx - tw / 2, cy - px_size / 2), r["Text"], font=font, fill=(25, 25, 25))

    d.text((MARGIN, 22), "PrintBridge-S3 丝印预览（TOP，100 × 70 mm）",
           font=font_title, fill=(20, 20, 20))
    img.save(PNG_OUT)
    print("saved:", PNG_OUT)


def draw_svg(rows, boxes):
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W_PX}" height="{H_PX}" '
        f'viewBox="0 0 {W_PX} {H_PX}" font-family="Microsoft YaHei, Segoe UI, sans-serif">',
        f'<rect width="{W_PX}" height="{H_PX}" fill="#ffffff"/>',
        f'<text x="{MARGIN}" y="26" font-size="18" font-weight="700" fill="#141414">'
        'PrintBridge-S3 丝印预览（TOP，100 × 70 mm）</text>',
    ]
    x0, y0 = mm2px(0, H_MM)
    x1, y1 = mm2px(W_MM, 0)
    parts.append(f'<rect x="{x0}" y="{y0}" width="{x1-x0}" height="{y1-y0}" fill="none" stroke="#282828" stroke-width="2"/>')
    for gx in range(0, int(W_MM) + 1, 10):
        px, _ = mm2px(gx, 0)
        parts.append(f'<line x1="{px}" y1="{y0}" x2="{px}" y2="{y1}" stroke="#e8e8e8"/>')
        parts.append(f'<text x="{px-6}" y="{y0-12}" font-size="10" fill="#969696">{gx}</text>')
    for gy in range(0, int(H_MM) + 1, 10):
        _, py = mm2px(0, gy)
        parts.append(f'<line x1="{x0}" y1="{py}" x2="{x1}" y2="{py}" stroke="#e8e8e8"/>')
        parts.append(f'<text x="{x0-20}" y="{py+4}" font-size="10" fill="#969696">{gy}</text>')
    for b in boxes:
        bx0, by0 = mm2px(b["x"] - b["w"] / 2, b["y"] + b["h"] / 2)
        bx1, by1 = mm2px(b["x"] + b["w"] / 2, b["y"] - b["h"] / 2)
        if b["part"] == "安装孔 M3":
            cx, cy = (bx0 + bx1) / 2, (by0 + by1) / 2
            parts.append(f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{abs(bx1-bx0)/2:.1f}" fill="none" stroke="#787878" stroke-width="2"/>')
        else:
            sw = 2 if b["ref"] == "U1" else 1
            parts.append(f'<rect x="{bx0:.1f}" y="{by0:.1f}" width="{bx1-bx0:.1f}" height="{by1-by0:.1f}" '
                         f'fill="none" stroke="#bebebe" stroke-width="{sw}"/>')
    for r in rows:
        size_mm = float(r["Size_mm"])
        px_size = max(9, int(size_mm * SCALE * 0.92))
        cx, cy = mm2px(float(r["X_mm"]), float(r["Y_mm"]))
        parts.append(f'<text x="{cx:.1f}" y="{cy + px_size*0.35:.1f}" font-size="{px_size}" '
                     f'fill="#191919" text-anchor="middle">{r["Text"]}</text>')
    parts.append('</svg>')
    with open(SVG_OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(parts))
    print("saved:", SVG_OUT)


SIZE = {
    "DC-005 50V 2A": (9, 11), "DC-005（可选）": (9, 11), "保险丝 2A": (3.2, 1.6),
    "AO4407A": (5, 4), "BZT52C12": (2.8, 1.8), "SMBJ15A": (4.6, 3.6), "SMBJ13CA": (4.6, 3.6), "MP2315": (5, 4), "MP2315GJ-Z": (3, 3), "100k EN 上拉": (1, 0.5), "10nF EN 对地": (1, 0.5), "105k": (1, 0.5), "20k": (1, 0.5), "0.1uF BST": (1.6, 0.8), "0603": (1.6, 0.8), "0.1uF VIN": (1.6, 0.8), "5.1k CC1 下拉": (1, 0.5), "5.1k CC2 下拉": (1, 0.5),
    "10µF/25V": (3.2, 1.6), "10µH/3A": (6.5, 6.5), "22µF/10V": (3.2, 1.6),
    "AMS1117-3.3": (6.5, 3.5), "SOT-89": (4.5, 2.5), "10µF/10V": (2, 1.2), "0.1µF": (1, 0.5),
    "CH340C": (10, 4), "S8050": (3, 1.6), "USB-C 16P": (9, 7.5),
    "ESP32-S3-N16R8 44P": (25.5, 18), "DevKitC 插座 69x25.4": (69, 25.4), "USB-A 母座": (14, 13.5),
    "USBLC6-2SC6": (3, 1.6), "22Ω": (1, 0.5), "轻触 6x6": (6, 6), "SW-SMD 3.9x3.0": (3.9, 3.0),
    "LED 0805": (2, 1.25), "100k": (1, 0.5), "10k": (1, 0.5),
    "测试点": (2, 2), "安装孔 M3": (3.2, 3.2), "0Ω 0805": (2, 1.25), "HDR 1x8": (20.3, 2.54),
}


def main():
    rows = build_rows()
    write_csv(rows)
    boxes = []
    for r in load_placement():
        w, h = SIZE.get(r["Part / Value"].strip(), (4, 3))
        if int(float(r["Rot"])) in (90, 270):
            w, h = h, w
        boxes.append({"ref": r["RefDes"], "part": r["Part / Value"].strip(),
                      "x": float(r["X_mm"]), "y": float(r["Y_mm"]), "w": w, "h": h})
    draw_svg(rows, boxes)
    draw_png(rows, boxes)


if __name__ == "__main__":
    main()

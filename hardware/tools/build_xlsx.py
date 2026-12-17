# 生成 PrintBridge-S3 硬件清单 xlsx（说明 + BOM + Netlist）
# 用法：python hardware/tools/build_xlsx.py
# 数据源：优先 hardware/tools/bom_source.csv（存在时），否则 hardware/bom.csv
import csv
import os

from openpyxl import Workbook
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter

HW = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOM_SRC = os.path.join(HW, "tools", "bom_source.csv")
if not os.path.exists(BOM_SRC):
    BOM_SRC = os.path.join(HW, "bom.csv")
OUT = os.path.join(HW, "PrintBridge-S3-硬件清单.xlsx")

HEADER_FILL = PatternFill("solid", fgColor="2C5AA0")
HEADER_FONT = Font(bold=True, color="FFFFFF", size=11)
TITLE_FONT = Font(bold=True, size=14, color="1F2D3D")
WARN_FONT = Font(bold=True, color="C0392B")
THIN = Side(style="thin", color="D0D7DE")
BORDER = Border(left=THIN, right=THIN, top=THIN, bottom=THIN)


def read_csv(path):
    with open(path, "r", encoding="utf-8-sig", newline="") as f:
        return list(csv.reader(f))


def display_width(text):
    w = 0
    for ch in str(text):
        w += 2 if ord(ch) > 0x2E80 else 1
    return w


def style_table(ws, header_row, last_row, last_col, wrap_cols=()):
    for c in range(1, last_col + 1):
        cell = ws.cell(row=header_row, column=c)
        cell.fill = HEADER_FILL
        cell.font = HEADER_FONT
        cell.alignment = Alignment(horizontal="center", vertical="center", wrap_text=True)
        cell.border = BORDER
    for r in range(header_row + 1, last_row + 1):
        for c in range(1, last_col + 1):
            cell = ws.cell(row=r, column=c)
            cell.border = BORDER
            cell.alignment = Alignment(vertical="top", wrap_text=(c in wrap_cols))
    for c in range(1, last_col + 1):
        best = 0
        for r in range(header_row, last_row + 1):
            best = max(best, display_width(ws.cell(row=r, column=c).value or ""))
        ws.column_dimensions[get_column_letter(c)].width = min(max(best + 2, 8), 60)


wb = Workbook()

# ---------- 说明 ----------
ws = wb.active
ws.title = "说明"
ws["A1"] = "PrintBridge-S3 网络打印盒 · 硬件清单"
ws["A1"].font = TITLE_FONT
ws.column_dimensions["A"].width = 22
ws.column_dimensions["B"].width = 96

rows = [
    ("目标", "ESP32-S3 局域网收打印数据（TCP 9100）→ 板载 USB Host → USB 打印机"),
    ("板型", "整板 100×70mm / 四层 / 板上直接贴 ESP32-S3-N16R8（44 脚，后期再焊排针）"),
    ("模块", "44 脚 N16R8：1/2=3V3、3=RST、21=5V、42=RXD、43=TXD、22/23/24/44=GND；GPIO33~37 被 PSRAM 占用"),
    ("芯片", "必须 ESP32-S3（S2/P4 亦可）；ESP32-C6/C3 无 USB OTG Host，接打印机无效"),
    ("电源", "12V 1500mAh 锂电池组（自带保护板，DC5.5×2.1 公头），配 12.6V/1A 充电器"),
    ("电源入口", "J1 DC-005 母座接电池放电口；电池为分口保护板，充电器直插电池自带充电口，板上不设充电电路"),
    ("续航估算", "18Wh：空闲约 0.05A@12V → 20h+；连续打印约 0.25~0.3A@12V → 约 5~6h"),
    ("充电时间", "12.6V/1A：空闲约 2h 充满；边充边打印约 3h；充电器插电池自带充电口，放电口仍接 J1"),
    ("VBUS", "打印机 5V 由板上 MP2315 从 12V 降压后独立供给（0.5A 限流），这是开发板缺的那一路"),
    ("烧录", "板上 CH340C + USB-C（GPIO43/44），配自动复位；板子上没有其它 USB 口"),
    ("模块供电", "实测模组自带 LDO（21 脚加 5V，1 脚出 3.3V）：默认短接 JP3 供 21 脚，JP1 不贴；模组 3V3 只接去耦 + TP5，不接板级 3V3"),
    ("Strapping", "30 脚 GPIO45 必须 10k 下拉，14 脚 GPIO46 保持低电平；不要上拉"),
    ("天线", "模块天线端朝板边，留 15mm 净空：不铺铜、不走线、不放电池"),
    ("USB 差分", "90Ω、等长 ±5mil、不打过孔、下方地平面连续、总长 <50mm"),
    ("电池尺寸", "约 55×69×18mm、140g（含插头线约 13cm），外壳按此预留"),
    ("保护", "电池自带保护板（过充/过放/过流），板上再加 2A 保险丝 + 防反接 + TVS"),
    ("布局", "板框 100×70mm；坐标见 Placement 表与 pcb-floorplan.svg；布线规则见 layout.md"),
]
r = 3
for k, v in rows:
    ws.cell(row=r, column=1, value=k).font = Font(bold=True)
    ws.cell(row=r, column=2, value=v).alignment = Alignment(wrap_text=True, vertical="top")
    r += 1

ws.cell(row=r + 1, column=1, value="风险提示").font = WARN_FONT
ws.cell(row=r + 1, column=2,
        value="HP LaserJet P1108 是主机型（GDI/DOT4）打印机，对 RAW 9100 中转的兼容性存在争议，"
              "投板前建议先用现有开发板注入 5V 验证一次能否出纸。").alignment = Alignment(
    wrap_text=True, vertical="top")

# ---------- BOM ----------
bom = read_csv(BOM_SRC)
ws2 = wb.create_sheet("BOM")
for row in bom:
    ws2.append(row)
style_table(ws2, 1, len(bom), len(bom[0]), wrap_cols={5})
ws2.freeze_panes = "A2"
ws2.auto_filter.ref = f"A1:{get_column_letter(len(bom[0]))}{len(bom)}"

# ---------- Netlist ----------
net = read_csv(os.path.join(HW, "netlist.csv"))
ws3 = wb.create_sheet("Netlist")
for row in net:
    ws3.append(row)
style_table(ws3, 1, len(net), len(net[0]), wrap_cols={4})
ws3.freeze_panes = "A2"
ws3.auto_filter.ref = f"A1:{get_column_letter(len(net[0]))}{len(net)}"


# ---------- Placement ----------
placement_path = os.path.join(HW, "placement.csv")
if os.path.exists(placement_path):
    place = read_csv(placement_path)
    ws4 = wb.create_sheet("Placement")
    for row in place:
        ws4.append(row)
    style_table(ws4, 1, len(place), len(place[0]), wrap_cols={7, 8})
    ws4.freeze_panes = "A2"
    ws4.auto_filter.ref = f"A1:{get_column_letter(len(place[0]))}{len(place)}"
    print("placement rows:", len(place) - 1)

# ---------- Silkscreen ----------
silk_path = os.path.join(HW, "silkscreen.csv")
if os.path.exists(silk_path):
    silk = read_csv(silk_path)
    ws5 = wb.create_sheet("Silkscreen")
    for row in silk:
        ws5.append(row)
    style_table(ws5, 1, len(silk), len(silk[0]), wrap_cols={2, 7})
    ws5.freeze_panes = "A2"
    ws5.auto_filter.ref = f"A1:{get_column_letter(len(silk[0]))}{len(silk)}"
    print("silkscreen rows:", len(silk) - 1)
wb.save(OUT)
print("saved:", OUT)
print("bom source:", BOM_SRC, "rows:", len(bom) - 1, "net rows:", len(net) - 1)

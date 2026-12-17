# 项目总览：ESP32-S3 网络打印盒（PrintBridge-S3）

> 一句话：**把一台只有 USB 口的老式打印机变成局域网网络打印机，顺带还能当蓝牙远程键盘。**
> 目标设备：HP LaserJet P1108（主机型 / GDI 打印机）；自研 PCB，12V 锂电池供电。

---

## 1. 分区总图

```
┌─────────────────────────── 硬件（自研板 100×70mm）───────────────────────────┐
│                                                                              │
│  ┌─ A 电源区 ─────┐   ┌─ B 主控区 ─────────┐   ┌─ C 打印接口区 ───────────┐  │
│  │ J1 电池输入     │   │ U1 ESP32-S3-N16R8  │   │ J2 USB-A 母座（Host）    │  │
│  │ F1 2A / Q1 防反接│──▶│ 5V→模组LDO→3V3     │   │ D2 ESD + 22Ω            │  │
│  │ D1 TVS / DZ1     │   │ JP3(贴0Ω)供5V      │   │ F2 0.5A + 100µF储能      │  │
│  │ U2 MP2315GJ-Z    │   │ 天线朝下 15mm净空   │   │ VBUS 5V 由板上给          │  │
│  │ 12V→5V/3A       │   └────────────────────┘   └──────────────────────────┘  │
│  │ U3 AMS1117→3.3V │   ┌─ D 烧录/日志区 ───┐   ┌─ E 人机/采样 ────────────┐  │
│  └─────────────────┘   │ U4 CH340C          │   │ SW1 BOOT / SW2 RST       │  │
│                        │ J3 USB-C + R_CC1/2 │   │ LED1 电源 / LED2 状态     │  │
│                        │ Q2/Q3 自动复位      │   │ R_BAT 分压 → GPIO1       │  │
│                        └────────────────────┘   │ TP1~TP5 测试点           │  │
│                                                 └──────────────────────────┘  │
└──────────────────────────────────────────────────────────────────────────────┘
                                    │
                     WiFi 2.4G / BLE 5（天线在 U1 上）
                                    ▼
        ┌──────────────── 软件（单文件固件 esp32-printer-remote.ino）─────────────┐
        │ ① WiFi 管理（5 组记忆 + AP 回退 + 30s 自愈）                             │
        │ ② WebServer（80）+ 网页后台 web_page.h                                  │
        │ ③ WebSocket（81，远控键盘实时指令）                                      │
        │ ④ BLE HID 键盘（HijelHID_BLEKeyboard / NimBLE）                          │
        │ ⑤ USB Host 打印转发（EspUsbHost，class 0x07，bulk OUT）                  │
        │ ⑥ 诊断与统计（/api/diag、转发字节、重试次数）                             │
        └──────────────────────────────────────────────────────────────────────┘
                                    ▼
                      电脑 spooler ─ RAW 9100 ─▶ 打印机出纸
```

---

## 2. 六个功能区块详解

### A 电源区（把 12V 电池变成三路干净电压）

| 环节 | 器件 | 作用 |
|---|---|---|
| 输入保护 | J1 DC-005（5.5×2.1）、F1 2A、Q1 AO4407A 防反接、D1 SMBJ13CA、DZ1 BZT52C12 | 插反、浪涌、过流保护 |
| 12V→5V | **U2 MP2315GJ-Z**（TSOT23-8，24V/3A，450kHz，VFB 0.8V） | 主 5V 轨；FB 分压 105k/20k；MODE→GND 走 PFM；EN 100k+10nF；BST 0.1µF |
| 5V→3.3V | **U3 AMS1117-3.3** | 只供 CH340C 与 LED（~30mA），几乎不热 |
| 打印机 VBUS | F2 0.5A 自恢复保险丝 + 100µF/10V | **这是开发板缺的那一路**，老开发板 OTG 口不输出 5V，打印机因此枚举失败 |
| 模组供电 | **JP3 贴 0Ω**（5V→模组 21 脚，用模组自带 LDO）；JP1 空置备用 | 实测模组带 LDO，两个 3.3V 域互相独立，避免反灌 |

电池：12V 1500mAh **分口**锂电（自带保护板）。放电口 → J1；充电口 → 12.6V/1A 充电器直插，**板上不做充电电路**。

### B 主控区（DevKitC 插座 + 2×1×22 母排针）

- 插座焊 2×1×22 母排针，开发板（N16R8）插上去；十六进制脚序与开发板排针一致\n- 16MB Flash + 8MB 八线 PSRAM；PSRAM 占用 **GPIO33~37**，这些脚禁止外接\n- ⚠️ 开发板自带两个 USB 口都**不要用**（native=GPIO19/20 与打印口冲突；UART 与 CH340C 抢总线）
- 关键引脚：`3`=RST、`21`=5V、`25/26`=GPIO19/20（USB D-/D+）、`31`=GPIO0、`40/41`=GPIO2/1、`42/43`=RXD/TXD
- Strapping：GPIO45 必须 10k 下拉，GPIO46 保持低
- 天线端朝板边，**15mm 净空**（不铺铜/不走线/不放电池）

### C 打印接口区（USB Host）

```
J2 USB-A(母) ─ D2 USBLC6-2SC6 ─ 22Ω ─ U1.GPIO19/20
        └─ VBUS ← F2 ← 5V 轨
```

- 打印机用 A 公—B 公 打印线接 J2
- 90Ω 差分、等长 ±5mil、不过孔、<50mm
- 固件用 **EspUsbHost** 找 class `0x07` 接口（HP 这台的 VID:PID = `03f0:002a`，复合设备），`vendorOpen(..., READ_ON_DEMAND)` 认领后用 **bulk OUT** 转发字节

### D 烧录/日志区（J3 + CH340C）

- 为什么需要：GPIO19/20 被打印占用，模块不能再当 USB 设备
- J3 USB-C → CH340C → UART0（GPIO43/44）
- **R_CC1/R_CC2 5.1k 下拉**：USB-C 做设备必须有的 Rd，否则 C-to-C 线不识别
- Q2/Q3 由 DTR/RTS 驱动 → 自动 EN/GPIO0，`arduino-cli upload` 免按键
- VBUS 经 D3(SS14)/JP2 可选给板子供电（台架调试）

### E 人机/采样区

- SW1=BOOT（GPIO0）、SW2=RST
- LED1 电源指示、LED2 状态（GPIO2：打印机就绪常亮 / 未就绪慢闪 / 配网快闪）
- R_BAT1/R_BAT2 100k/10k → GPIO1（ADC 测电池电压，`battery_v`）
- TP1~TP5：12V / 5V / 板级 3V3 / GND / 模组 3V3

### F 软件区（单文件固件 + 网页）

| 模块 | 关键行为 |
|---|---|
| WiFi 管理 | 记住最多 5 组；连不上自动开热点 `ESP32-Bridge/12345678`；**AP+STA 双模，每 30s 重试连回**（老固件会永久卡在 AP） |
| WebServer :80 | 状态/模式切换/WiFi 扫描增删/重启；`/api/status`、`/api/diag`、`/api/printer/reconnect` |
| WebSocket :81 | 网页虚拟键盘 → `key/char/text/modifier/media` 指令 |
| BLE 键盘 | 设备名 `ESP32 Remote`，KEY_*/MEDIA_* 映射，支持组合键 |
| 打印转发 | TCP 9100 → 8KB 缓冲 → USB bulk OUT 同步写；USB 失败重试 2 次；统计字节数、失败数 |
| 诊断 | 设备数/vid:pid/接口 class/端点/claim 结果，一眼看出"打印机没被认到"卡在哪 |

---

## 3. 端到端数据流（打印一页纸发生了什么）

1. 电脑驱动把页面渲染成光栅流，spooler 先写 PC 上的 spool 文件
2. spooler 按 RAW 9100 连 `192.168.x.x:9100`，流式发数据
3. 固件 `servePrintClient()` 每轮读 ≤8KB → `usb.vendorWrite()` 同步写 bulk OUT
4. 打印机缓冲满 → USB NAK → 写入阻塞 → TCP 窗口收缩 → 电脑自然降速（**天然流控**）
5. 打印机边收边成像，出纸；固件统计 `job_bytes` 并在网页显示

**不缓存整单**：一页 A4@600dpi 光栅约 4.35MB，ESP32 只有 ~250KB 可用堆 —— 也正因如此**不需要 SD 卡**。

---

## 4. 关键工程决策与理由

| 决策 | 理由 |
|---|---|
| **必须 ESP32-S3（S2/P4 亦可）** | 只有它们有 USB OTG 控制器；C6/C3 的 USB 是固定设备角色，接打印机无效 |
| **板载供 VBUS** | 实测老开发板 OTG 口不输出 5V（U 盘灯不亮），打印机永远枚举不到 |
| **JP3 用 0Ω 而非排针** | 实测模组自带 LDO；0Ω 更便宜/省通孔，同时保留"拆开测电流/换模组"的能力 |
| **J3 保留 USB-C + CH340C** | 无 OTA 分区，必须有线烧录；同时提供 115200 日志（调试全靠它） |
| **0.1µF 全板统一 C5137636** | 只备一种料（8 颗），0603 X7R 50V |
| **分口电池、板上不充电** | 分口保护板充放电气路独立，J6 并联充电方案不成立，已删除 |

---

## 5. 风险与待验证项

| 风险 | 现状 | 应对 |
|---|---|---|
| **P1108 对 RAW 9100 的兼容性** | 有成功（OpenWrt+p910nd）也有失败案例 | **投板前先用开发板+供电验证能出纸**；失败则改 Linux 小主机 + CUPS |
| 模块换料（如换 MPS 原装 MP2315） | 引脚号不同 | 换料必须重对引脚（现为杰盛微 C49367820 脚位） |
| PSRAM 占用 GPIO33~37 | 已在网表标 NC | 不要外接 |
| USB-C CC 电阻 | 已补 5.1k×2 | — |
| VBUS 电流 | 打印机接口约 100~500mA | 板上 0.5A 限流 + 100µF |

---

## 6. 交付物清单

| 类别 | 文件 |
|---|---|
| 固件 | [esp32-printer-remote.ino](../esp32-printer-remote.ino)、[web_page.h](../web_page.h)、[sketch.yaml](../sketch.yaml) |
| 硬件工程包 | [hardware/README.md](../hardware/README.md)（总览）、[schematic.md](../hardware/schematic.md)（原理图）、[netlist.csv](../hardware/netlist.csv)（138 行）、[bom.csv](../hardware/bom.csv)（48 项） |
| 布局/布线 | [placement.csv](../hardware/placement.csv)（49 器件坐标）、[pcb-floorplan.svg](../hardware/pcb-floorplan.svg)、[layout.md](../hardware/layout.md) |
| 丝印 | [silkscreen.csv](../hardware/silkscreen.csv)（51 条）、[preview-silkscreen.png](../hardware/preview-silkscreen.png) |
| 打样与自检 | [bring-up.md](../hardware/bring-up.md)、[PrintBridge-S3-硬件清单.xlsx](../hardware/PrintBridge-S3-硬件清单.xlsx)（5 表） |

---

## 7. 当前状态

- ✅ 固件：S3 / C6 双 profile 编译通过；8KB 缓冲 + 重试 + 统计已加
- ✅ 硬件资料：BOM / 网表 / 布局 / 布线规则 / 丝印 / 自检清单全部齐备且相互一致
- ⏳ 待做：投板前用开发板验证 P1108 能否出纸 → 画 PCB → 打样 → 按 bring-up.md 上电自检

# ESP32-Printer-Remote

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![Platform](https://img.shields.io/badge/platform-ESP32--S3-blue)](https://www.espressif.com/)
[![Arduino](https://img.shields.io/badge/Arduino-IDE-green)](https://www.arduino.cc/)

**让旧打印机变身网络打印机 + 让手机/电脑变身无线键盘 —— 一个ESP32-S3全搞定**

> **来源说明**：本项目基于 [maomao717/esp32-printer-remote](https://github.com/maomao717/esp32-printer-remote) 改造。
> 原项目提供了 ESP32-S3 双模式（打印转发 + BLE 键盘）的固件雏形；本仓库在其基础上重做了 v6.0 固件、
> 增加自研 PCB（原理图 / PCB / BOM 见 [`hardware/`](hardware/)）、把 USB Host 打印调通
> （HP LaserJet P1108，RAW 9100 → bulk OUT，64 字节分块）并补充了调试总结（[`docs/final-report.md`](docs/final-report.md)）。
> 上游原仓库保留为 git remote `upstream`。


## 📌 简介

ESP32-Printer-Remote 是一个基于 **ESP32-S3** 的双模式 USB 桥接器固件。它充分利用了 S3 芯片的原生 USB-OTG 功能，实现两种实用模式：

| 模式 | 功能 | 应用场景 |
|------|------|----------|
| 🖨️ **打印模式** | USB打印机 → 网络打印机 | 办公室/家庭共享老旧USB打印机 |
| 🎮 **远控模式** | 模拟键盘（有线/蓝牙） | PPT遥控、电脑远程控制、智能家居中控 |

### 特性一览

- ✅ **双模式切换**：网页后台一键切换，无需重新烧录
- ✅ **多WiFi支持**：可保存最多5个WiFi，自动连接最强信号
- ✅ **网络自适应**：支持客户端模式（连路由器）和热点模式（AP）
- ✅ **完整Web后台**：状态监控、WiFi管理、虚拟键盘、系统设置
- ✅ **WebSocket实时通信**：按键响应迅速，延迟低
- ✅ **蓝牙远控**：BLE HID 键盘，Windows / macOS / 安卓 / iOS 均可配对


## 🛠️ 硬件要求

| 项目 | 要求 |
|------|------|
| 开发板 | **ESP32-S3**（必需，其他型号无原生USB-OTG） |
| USB接口 | 需要原生USB口（USB-C或Micro-USB均可） |
| 打印机 | 支持标准USB打印协议（HP、Epson、Canon、Brother等） |
| 供电 | USB供电即可，无需额外电源 |

⚠️ **注意**：ESP32（经典版）、ESP32-C3、ESP32-S2 均不适用本固件，必须使用 **ESP32-S3**。

### 芯片兼容性

固件已做编译期能力判定（`HAS_USB_HOST`），不同芯片自动裁剪功能：

| 芯片 | 打印模式（USB Host） | 远控模式（BLE 键盘） | 编译 |
|------|----------------------|----------------------|------|
| **ESP32-S3** | ✅ | ✅ | `arduino-cli compile --profile esp32s3 .` |
| ESP32-S2 / P4 | ✅ | ✅ | 需要对应 profile（同样有 OTG） |
| **ESP32-C6** | ❌ 无 USB OTG Host 控制器 | ✅ | `arduino-cli compile --profile esp32c6 .` |
| ESP32-C3 / C2 / H2 / 经典 ESP32 | ❌ | ✅（BLE 视型号） | — |

ESP32-C6/C3 只有 USB Serial/JTAG（设备侧，用来烧录/看日志），**没有 OTG 控制器，
物理上无法做 USB Host**，所以接打印机这条路在这类芯片上不存在。
只有 ESP32-S2 / S3 / P4 能做打印模式。


## 🚀 快速开始

### 1. 环境准备

- 安装 [Arduino IDE](https://www.arduino.cc/en/software)（2.x 即可）
- 安装 ESP32 开发板支持：工具 → 开发板管理器 → 搜索 `esp32`
  - ⚠️ 必须用 **Espressif 官方 3.3.x** 版本（本仓库 `sketch.yaml` 已锁定 3.3.12）
  - 不要用某些镜像源的 `4.0.0-alpha*-cn`：它不带 ESP-IDF 的 `usb/usb_host.h` 头文件，`EspUsbHost` 无法编译
- 安装依赖库（库管理器搜索安装）：

  | 库 | 版本 | 用途 |
  |----|------|------|
  | `EspUsbHost` | 2.10.x | USB Host，打印机类 0x07（底层走 vendor bulk 通道） |
  | `HijelHID_BLEKeyboard` | 0.6.x | BLE HID 键盘 |
  | `NimBLE-Arduino` | 2.5.x | BLE 协议栈（`HijelHID_BLEKeyboard` 依赖） |
  | `WebSockets` by Markus Sattler | 2.7.x | 网页远控实时通信 |
  | `ArduinoJson` by Benoit Blanchon | 7.x | 配置与 API 的 JSON |

> 说明：早期版本用的 `BleKeyboard`、`Adafruit TinyUSB` 已经不再需要。
> ESP32-S3 只有一个 USB OTG 控制器，同一时刻只能做 Host 或 Device，
> 本固件把 OTG 固定给打印机（Host），所以远控只走蓝牙，没有“有线 HID”模式。

### 2. 开发板设置（重要！）

| 设置项 | 值 |
|--------|-----|
| Board | **ESP32S3 Dev Module** |
| USB Mode | **Hardware CDC and JTAG**（默认，OTG 口留给打印机） |
| USB CDC On Boot | **Enabled**（这样 `Serial` 日志走 USB，方便调试） |
| Partition Scheme | Default 4MB with spiffs |

### 3. 烧录固件

本仓库带 `sketch.yaml`，把开发板版本和库版本都固定住了，用 arduino-cli 最省事：

```bash
# 编译（首次会下载 esp32 3.3.12 平台及所需库）
arduino-cli compile --profile esp32s3 .

# 烧录到 COM5（换成你自己的串口）
arduino-cli upload --profile esp32s3 -p COM5 .
```

用 Arduino IDE 也可以：打开 `esp32-printer-remote.ino`，
按上表选好开发板选项，点“上传”。IDE 里请选择 `ESP32S3 Dev Module`
并确认开发板管理器装的是官方 3.3.x 包。

> ⚠️ 固件编译后约占 1.29MB / 1.31MB，接近默认 4MB 分区表的极限。
> 如果以后加功能超了，请把 Partition Scheme 换成 `Huge APP (3MB No OTA)`。

> ⚠️ 供电：官方 ESP32-S3-DevKitC-1 的 OTG 口**不给外设供电**。
> 用打印模式时，需要给打印机单独供电，或使用带供电的 USB HUB；
> 建议用 Freenove ESP32-S3-WROOM 这类 OTG 口能出 5V 的板子。


### 4. 首次配置

1. 烧录完成后，ESP32-S3 会创建热点：**ESP32-Bridge**，密码：`12345678`
2. 手机/电脑连接该热点
3. 浏览器访问 **`http://192.168.4.1`**
4. 在"WiFi管理"中添加你家的WiFi信息
5. 设备自动切换至内网模式，记下新的IP地址


## 📱 使用指南

### 打印模式

1. 将USB打印机连接到ESP32-S3的**原生USB口**（OTG 口，不是 UART/CH343 那个口）
2. 确保ESP32已连接到网络
3. 在Windows中添加打印机：
   - 控制面板 → 设备和打印机 → 添加打印机
   - 选择"通过手动设置添加本地打印机或网络打印机"
   - 创建新端口 → Standard TCP/IP Port
   - 输入ESP32的IP地址，端口号 `9100`
   - 选择你的打印机驱动完成安装
   - **"启用双向支持"开/关都可以**（本版固件两种都验证过）；如果驱动一直等状态，关掉它（`EnableBIDI=False`）

命令行等价做法（无需管理员）：

```powershell
Add-PrinterPort -Name "IP_192.168.3.31" -PrinterHostAddress "192.168.3.31" -PortNumber 9100
Add-Printer -Name "HP P1108 (网络)" -DriverName "HP LaserJet Professional P1108" -PortName "IP_192.168.3.31"

# 关掉双向支持
$p = Get-CimInstance Win32_Printer -Filter "PortName='IP_192.168.3.31'"
$p.EnableBIDI = $false; Set-CimInstance -InputObject $p
```

### 双面打印（手动，当前可用流程）

P1108 没有自动双面器，用 Word 的「手动双面」：

1. Word → 打印 → `Print One Sided` 下拉 → **`Manually Print on Both Sides`** → Print
2. 第一面打完（**不会弹"翻页"提示**）→ 取出纸，**已打印面朝下、顶边朝里**放回进纸盒
3. **开合一次打印机盖板** → 打印机会继续把第二面打完
4. 完成

> - 不要选 `Print on Both Sides (Long Edge)`（只出一半就停）
> - `Only Print Odd Pages` / `Only Print Even Pages` 奇偶页法顺序会对不上，别用
> - 失败作业留在队列里会 `Retained` 反复重试 → `Get-PrintJob ... | Remove-PrintJob` 清掉再试
> - 调试记录与根因分析见 [`docs/final-report.md`](docs/final-report.md)

### ⚠️ 硬件前提：OTG 口必须能给外设供电（VBUS）

这是最容易踩的坑，**排查时先看这一步**：

```bash
curl http://<设备IP>/api/diag
```

- `usb_host_started: true` → 固件里的 USB Host 驱动正常
- `connect_events: 0` 且 `device_count: 0` → **总线上从来没有设备接入**，几乎一定是 OTG 口没输出 5V

大量 ESP32-S3 开发板（尤其是 DevKitC-1 及其克隆板）的 OTG 口 **只把 VBUS 单向灌进板子，不往外供电**。
打印机 USB 接口拿不到 5V 就不会上拉 D+，Host 自然永远扫不到设备（哪怕打印机自己插着市电）。

判断方法：把 U 盘/鼠标插到同一个 OTG 口，**指示灯不亮 = 没有 VBUS**。

三种解决办法（按推荐顺序）：

| 方案 | 做法 | 成本 |
|------|------|------|
| 带供电的 USB HUB | 板子 OTG 口 → HUB 上游口 → 打印机插 HUB 下游口；HUB 用自带电源供电 | 30~50 元 |
| 自供电扩展坞/显示器 USB 口 | 同上，用现成的显示器 USB HUB 当供电+中转 | 0 |
| 改线注入 5V | 剪一根 USB 延长线，VBUS 接板子 `5V` 引脚、GND 共地，D+/D- 直通 | 0，需动手 |

> 另外：HP P1102/P1108 这类主机型打印机（GDI 驱动）第一次上电可能先以
> "Smart Install 虚拟 U 盘" 身份枚举。固件已排除 U 盘/HID/CDC/HUB 类，不会误认；
> 如果 `/api/diag` 里看到 class=8 的设备，说明需要在 Windows 上用 HP 的
> `SIUtility` 关掉 Smart Install，再重新插拔。
> 转成正常打印机后应枚举为 `03f0:002a`（HP LaserJet Professional P1108，复合设备）。

### 远控模式

1. 切换至远控模式（网页后台点击“远控模式”）
2. 电脑 / 手机蓝牙搜索 `ESP32 Remote` 并配对
3. 访问网页后台，使用虚拟键盘控制设备：
   - 点击按键 → 电脑收到对应按键
   - 输入文本 → 电脑自动打字
   - 组合键：先点亮 Ctrl/Alt/Shift/Win，再点击目标键
   - 媒体控制：音量、播放/暂停等


## 🌐 网页后台功能

| 页面 | 功能 |
|------|------|
| 状态仪表盘 | 当前模式、IP地址、WiFi信号、内存使用 |
| 打印模式 | RAW端口信息、Windows添加教程 |
| 远控模式 | 虚拟键盘、文本发送、修饰键、媒体控制 |
| WiFi管理 | 扫描WiFi、查看已保存网络、手动添加/删除 |
| 系统设置 | 重启设备 |


## 📡 API接口

适用于二次开发，可通过HTTP请求控制设备：

```bash
# 获取状态
GET /api/status
# 返回：mode / printer_ready / usb_host_supported / ble_connected / ip / ssid / heap
#      + 打印统计：job_active / job_bytes / last_job_bytes / printed_total / job_errors

# 切换模式
GET /api/mode?mode=printer   # 打印模式
GET /api/mode?mode=remote    # 远控模式

# 扫描WiFi
GET /api/scan

# 获取WiFi列表
GET /api/networks

# 添加WiFi
POST /api/wifi/add
Content-Type: application/json
{"ssid":"你的WiFi", "password":"密码"}

# 清空WiFi
GET /api/wifi/clear

# 重启设备
GET /api/reboot

# USB 诊断（打印机没被识别时先看这个）
GET /api/diag
# 返回：usb_host_started / connect_events / device_count /
#       每个设备的 vid:pid、产品名、接口 class、端点、是否已 claim
#       打印统计：printed_total / last_job_bytes / write_retries / job_errors

# 手动重扫打印机（拔插后不等自动扫描）
GET /api/printer/reconnect
```

### 打印链路与缓冲

- **不缓存整份作业**：Windows spooler 先把作业写到 PC 的 spool 文件，再按 RAW 9100 流式发过来；
  ESP32 只做 **8KB 中转缓冲**，收到就同步写进打印机 bulk OUT
- **流控天然存在**：打印机缓冲满时 USB bulk 会 NAK，`vendorWrite()` 阻塞等待，TCP 窗口随之收缩
- **USB 写失败重试**：最多重试 2 次（共 3 次尝试）；若传输中途失败后重试，可能重复少量字节
  （该页本来也会打歪，重试只对偶发错误有效）
- **网页显示**「本次 / 累计转发字节」，`/api/status` 里也有 `job_bytes`、`printed_total`
- **不需要 SD 卡**：一页 A4@600dpi 光栅约 4.35MB，ESP32 只有 ~250KB 可用堆；
  整页/整单缓存既做不到也没必要，断网时让 PC 重打才是正确做法


> **想了解完整工作流程与踩坑记录？** 看 [docs/workflow.md](docs/workflow.md)（6 个阶段、7 条可复用方法、12 个坑）。\n>\n> **想快速理解整个项目？** 看 [docs/overview.md](docs/overview.md) —— 按「电源区 / 主控区 / 打印接口区 / 烧录区 / 人机区 / 软件区」六块解释，含数据流与关键工程决策。

## 📁 项目结构

```
ESP32-Printer-Remote/
├── esp32-printer-remote.ino   # 主程序（WiFi/Web/WebSocket/打印/BLE 键盘）
├── web_page.h                 # 网页前端（放头文件里，避免 .ino 原型预处理解析 JS）
├── sketch.yaml                # arduino-cli 编译配置（esp32s3 / esp32c6 两个 profile）
├── docs/overview.md           # 项目总览（分区块解释 + 数据流 + 决策记录）
├── hardware/                  # 自研 PrintBridge-S3 载板工程包
│   ├── README.md              #   ├ 工程总览：方案/板型/关键约束
│   ├── PrintBridge-S3-硬件清单.xlsx  #  ├ BOM + 网表 + 说明（三表，推荐）
│   ├── schematic.md           #   ├ 逐模块原理图 + 引脚级连接表（立创EDA 照画）
│   ├── placement.csv          #   ├ 布局坐标表（41 个器件）
│   ├── pcb-floorplan.svg      #   ├ 按比例布局平面图
│   ├── layout.md              #   ├ 叠层/布线顺序/DRC/丝印规则/下单检查
│   ├── silkscreen.csv         #   ├ 丝印清单（52 条标注）
│   ├── pcb-placement.svg      #   ├ 早期示意布局
│   ├── pcb-block-diagram.svg  #   ├ 系统框图
│   ├── bom.csv                #   ├ 元件清单（UTF-8 with BOM，Excel 直接开）
│   ├── netlist.csv            #   ├ 网络连接表
│   ├── bring-up.md            #   ├ 打样回板上电自检清单
│   └── pcb-design.md          # 设计说明、取舍与打印机兼容性风险
├── README.md                   # 项目说明
└── LICENSE                     # MIT许可证
```

> **想自己画板**（12V 锂电池 + USB-A Host 口 + 板载 5V VBUS）看
> [hardware/README.md](hardware/README.md) 与 [hardware/schematic.md](hardware/schematic.md)；
> 上面写清了**为什么必须 ESP32-S3 而不是 C6**、电源树、USB 90Ω 差分走线、烧录口与参考 BOM。
>
> 板上额外引出的电池采样（GPIO1）/ 状态灯（GPIO2）由固件顶部 `BOARD_REV` 开关控制：
> 老开发板保持 `0`，自制板改成 `1`（或编译时加 `-DBOARD_REV=1`），
> 之后 `/api/status` 会多出 `battery_v` 字段。


## 📄 许可证

MIT License


## 🤝 贡献

欢迎提交Issue和Pull Request！


## 📧 联系方式

- 作者：[你的名字]
- GitHub：[你的GitHub用户名]
- 项目地址：https://github.com/你的用户名/ESP32-Printer-Remote
```

---

## 建议的 Git 忽略文件 (.gitignore)

```gitignore
# Arduino
*.ino.precompiled
*.ino.tmp
*.ino.with_bootloader.bin
*.ino.bin
*.ino.dSYM/
*.ino.elf
*.ino.eep
*.ino.hex
*.ino.map

# PlatformIO
.pio/
.pioenvs/
.piolibdeps/

# IDE
.vscode/
.idea/
*.swp
*.swo

# Build outputs
/build/
/output/

# Personal config
/secrets.h
/preferences.dat
```

---


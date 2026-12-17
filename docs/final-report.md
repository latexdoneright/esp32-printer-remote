# PrintBridge-S3 调试总结

> 2026-12-17 晚 ~ 12-18 凌晨
> 目标：把 HP LaserJet P1108（只有 USB、主机型/GDI）变成局域网网络打印机；
> 自研 ESP32-S3 板，打印模式 = TCP 9100 → USB Host → 打印机。

---

## 0. 最终状态（已验证）

| 项 | 值 |
|---|---|
| 固件 | `esp32-printer-remote.ino`（`--profile esp32s3`），1,315,528 B（41% flash），RAM 77,656 B（23%） |
| 设备 IP | `192.168.3.31`（MAC `98:A3:16:F0:2C:E4`，路由器已做静态绑定） |
| SSID / mDNS | `319wifi` / `esp32printer.local` |
| 打印机 | HP LaserJet P1108，USB `03f0:002a`，interface 0 class 7，bulk OUT `0x01`，`CMD:ZJS` |
| 打印链路 | PC（Wi‑Fi 192.168.3.6）→ 路由器 → ESP32‑S3:9100 → USB → 打印机（**Wi‑Fi 到 ESP，USB 线到打印机**） |
| 实测吞吐 | 46,530 B / 1.81 s（≈25.7 KB/s）、46,780 B / 1.76 s、46,833 B / 2.35 s |
| 统计 | 最近一次上电以来 `printed_total: 109,577`、`job_errors: 0`、`write_retries: 0` |
| 双面 | Word「Manually Print on Both Sides」→ 第一面打完 → 翻纸放回 → **开合一次打印机盖板** → 自动打完第二面 ✅ |

**常用入口**：状态页 `http://192.168.3.31/`（或 `http://esp32printer.local/`）、`/api/status`、`/api/diag`。

---

## 1. 平时怎么用（多台电脑）

ESP 对外就是一台 **RAW 9100 网络打印机**，每台电脑各配一次，之后 Ctrl+P 即可。

Windows 每台电脑：装 **HP LaserJet Professional P1108** 驱动 → 添加打印机 →「使用 IP 地址或主机名添加打印机」→
主机 `192.168.3.31`（或 `esp32printer.local`）、端口 `9100`、TCP/IP 设备 → 选 P1108 驱动。

```powershell
Add-PrinterPort -Name "IP_192.168.3.31" -PrinterHostAddress "192.168.3.31" -PortNumber 9100
Add-Printer -Name "HP_P1108_ESP32" -DriverName "HP LaserJet Professional P1108" -PortName "IP_192.168.3.31"
```

- 每台电脑都要装 HP 驱动（P1108 是主机型：页面在 PC 上渲染成 **ZJS** 字节流，ESP 不解析）
- 路由器已把 MAC `98:A3:16:F0:2C:E4` 固定为 `192.168.3.31`；也可用 `esp32printer.local`
- ESP 单连接、按作业顺序处理；多台同时打会排队
- 板子供电别接在某台电脑的 USB 口上（那台关机就全断）；5V 充电头即可
- 失败作业会在 Windows 队列变成 `Error, Printing, Retained` 并反复重试 → 先删掉：
  `Get-PrintJob -PrinterName HP_P1108_ESP32 | Remove-PrintJob`
- 当前这台电脑的 `EnableBIDI=True`（试回传时打开的），打印正常；`EnableBIDI=False` 也能打

### 双面打印（目前唯一可用流程）

1. Word → 打印 → `Print One Sided` 下拉 → **`Manually Print on Both Sides`** → Print
2. 第一面打完（**Word 不会弹"翻页"提示**）→ 取出纸，**已打印面朝下、顶边朝里**放回进纸盒
3. **打开打印机盖板再合上**（相当于替我们点了没弹出来的"翻页继续"）
4. 打印机继续把第二面打完 ✅

> - 别选 `Print on Both Sides (Long Edge)`（只出一半就停）
> - 奇偶页法（`Only Print Odd/Even Pages`）顺序对不上，不要用（见 §3.5）
> - 双面时 Word 第一面与 `Only Odd` 的字节数不同（28,090 vs 18,013），两者不是同一套分页/版面

---

## 2. 排错速查（这次实际遇到过的）

| 症状 | 原因 | 处理 |
|---|---|---|
| 所有 USB bulk 写 1 秒超时；重启后能写一次 64B，之后全失败 | **ESP32‑S3 DWC2 SG‑DMA 硅片 bug**：单次 bulk OUT >1 个 MPS(64B) 冻结控制器 | 固件把数据切成 ≤64B 单 MPS 传输（已改） |
| 写 64B~1KB 后超时，`GET_PORT_STATUS=0x28` | **缺纸**（打印机自己报） | 装纸；装好后读 `0x18` |
| 装纸后仍不收数据（PJL USTATUS `CODE=10023` 忙） | 打印机卡在"缺纸/忙"状态 | **断电重启打印机** |
| `job_errors` 猛涨、队列堵住、后续打印不动 | 失败作业 `Error, Printing, Retained`，spooler 反复重试 | `Remove-PrintJob` 清队列 |
| Word 手动双面不弹翻页框 | 走 RAW 9100 没有 USB 那条双向通道（详见 §3.4） | 翻纸后**开合盖板**续打 |
| `GET_PORT_STATUS=0x28` 但纸盒有纸 | 打印机自己的纸路/传感器状态（重放纸盒、按继续） | 以它从 `0x18` 变 `0x28` 为准 |

USB 诊断：`curl http://192.168.3.31/api/diag`（`usb_host_started` / `printer_ready` / `printer_vidpid` / `connect_events` / `device_count` / `print` 统计）。

---

## 3. 关键调试历程

### 3.1 核心坑：ESP32‑S3 DWC2 SG‑DMA 冻结 → 64 字节分块

- 现象：打印机枚举成功（`printer_ready=true`，bulk OUT 0x01），但 `usb.vendorWrite()` 1 秒超时；重试 3 次全挂。
- 对比实验：**重启后立刻发 64 字节 → 成功（printed_total=64）**；先发 63B/64B 后，第二个 64B 就失败；先 8KB 再 64B 也失败（只有重新上电才恢复）。
- 根因：ESP32‑S3 的 DWC2 控制器在 SG‑DMA 模式下，一次 bulk OUT 传输若需要多个 DMA 描述符（>1 MPS，全速=64B）就会**冻结控制器**。网上同款案例：esphome-usbip-printer（HP P1102w on ESP32‑S3）的 workaround。
- 修复：把每个 TCP 读块切成 ≤64 B，逐块 `usb.vendorWrite()`；并 `vendorSetAutoZlp(true)`（整 MPS 传输后补 ZLP）。重试逻辑保留。
- 结果：46,530 B 在 1.81 s 内写完、0 错误、0 重试。

### 3.2 打印机类控制请求：确认型号、语言、缺纸

打开打印机后读两个标准请求（打印类 0x07）：

```
GET_DEVICE_ID       → MFG:Hewlett-Packard;MDL:HP LaserJet Professional P1108;CMD:ZJS...
GET_PORT_STATUS     → 0x18（Selected + Not Error）= 就绪
                    → 0x28（Paper Empty）          = 缺纸
```

- `CMD:ZJS` 确认是 **ZJS 主机型语言**（PC 驱动渲染，ESP 只是透明转发）
- `0x28` 出现时：打印机会先收一点数据（64~1024B）然后 NAK → 写超时 → 作业 ABORT（不是 ESP 的错）
- 缺纸后有时打印机进入"忙"状态，装纸也不会恢复 → 断电重启打印机才恢复
- bulk IN 上能看到它的主动状态：`@PJL USTATUS DEVICE … CODE=40120 … ONLINE=TRUE`；缺纸/忙时出现 `CODE=10023`

### 3.3 Retained 失败作业会把队列堵死

失败作业留在队列里变成 `Error, Printing, Retained`，Windows 的 spooler 会不停重试（我们见过 job_errors 4→16、write_retries 涨到 48）。表现就是后面点打印也没反应。
→ 失败后先清队列（`Remove-PrintJob`）。

### 3.4 Word 手动双面为什么不弹"翻页"提示

- 直连 USB 时正常弹框；走我们的 RAW 9100 不弹。
- 原因：直连 USB 时有**双向通道**（驱动能读打印机状态）；RAW 9100 没有。Word 的流程是「第一面作业成功完成 → 弹框 → 确认 → 第二面」，第一步失败或拿不到状态就不弹。
- 这次尝试过/验证过：
  1. 第一遍作业其实**成功**了（28,090 B，0 错误）→ 仍然不弹 → 不是打印失败
  2. 固件加 **bulk IN → TCP relay**（`relayPrinterInToClient()`）：把打印机的回传 `client.write()` 回客户端；
  3. 打开 Windows `EnableBIDI=True`（驱动开始多发 PJL 头 `@PJL SET LANGUAGEHINT=ZJS` / `@PJL JOB`）；
  4. 串口验证 relay 生效：`relay IN->TCP 59 bytes … @PJL USTATUS DEVICE CODE=40120`；但 Word 还是不弹 → Windows 标准 TCP/IP 端口不把 9100 的回传交给驱动（它认的是 SNMP 那条路）
- **可行的绕过办法**：第一面打完后，翻纸放回、**开合一次打印机盖板** → 打印机继续把第二面打完（等效点了那个不出现的"翻页继续"）
- 其它：Word 的 `Print on Both Sides (Long Edge)` 只会出偶数页（2、4）就停；`Only Print Odd/Even Pages` 顺序乱。

### 3.5 奇偶页法（路线 B）顺序不对，弃用

- `Only Print Odd Pages` → 翻纸 → `Only Print Even Pages`：两遍都能打出来（18,013 / 16,621 B），但页码配对/顺序对不上（Word 的"在纸张正面/背面打印"选项没调通）。
- 结论：不用奇偶页法，用 §1 的 Manually + 盖板续打。

---

## 4. 本轮固件改动（相对上一版 v6.0）

- **64B 分块 bulk OUT**（规避 DWC2 SG‑DMA 冻结）+ `vendorSetAutoZlp(true)`
- 打开时读 `GET_DEVICE_ID` / `GET_PORT_STATUS` 并打日志
- **`relayPrinterInToClient()`**：bulk IN 回传（PJL USTATUS 等）→ `client.write()` 回 TCP 客户端；失败重试前读 IN 并转发；每块后 25ms 轮询、空闲 5ms、收尾 80ms
- 修 `jobErrors` 双计数（以前一次失败 +2）
- 诊断日志：`got N bytes`、≤128B 小块的 ASCII、`lastErrorName()`、relay 日志
- USB 相关 `esp_log_level_set(..., ESP_LOG_WARN)`
- 统计字段：`printed_total` / `job_bytes` / `last_job_bytes` / `job_errors` / `write_retries`

编译：`arduino-cli compile --profile esp32s3 .` → 1,315,528 B（41%），RAM 77,656 B（23%）。
烧录：`arduino-cli upload --profile esp32s3 -p COM3 .`（COM3 = 板载 CH340C；自动复位可用，偶尔需按住 SW1 配合）。

---

## 5. 未做 / 以后可做

- **手机直接打印**：不可行。ESP 只有 RAW 9100，无 IPP/Mopria；手机也没有 ZJS 渲染。要手机打印得在 PC/NAS 跑 CUPS + foo2zjs，手机走 IPP/AirPrint 发到 CUPS，CUPS 渲染 ZJS 后发 ESP:9100。
- **ESP 上渲染文件 → ZJS**：可行但重（600dpi A4 1-bit 位图 4.35 MB/页 + JBIG 编码 + 字体/排版），本次决定不做，PC 驱动渲染即可。
- **让 Word 自动弹翻页框**：要在 ESP 上模拟 SNMP / HP 状态 OID（或 HP 的 bidi 通道），工作量大、未必成 → 未做；用盖板续打代替。
- **把缺纸/就绪状态暴露到 `/api/status` 或网页**：现在只在打开时读一次并打日志，未存字段。
- **掉电统计清零**：`printed_total` 等是内存变量，重启归零（正常）。
- **奇偶页顺序**：未解决（已弃用）。
- 状态页目前只有状态/控制，没有作业进度。

---

## 6. 测试记录摘要

| 项目 | 数值 |
|---|---|
| 4 页测试 docx（Word 双面(长边)） | 40,739 B / 1.13 s → 只出 2、4 页就停 |
| Windows 测试页 | 46,530 B / 1.81 s；46,780 B / 1.76 s；46,833 B / 2.35 s；46,853 B / 3.99 s；46,711 B — 均 0 错误 |
| 9 页 cet6_word.docx `Manually` 第一面 | 28,090 B / 4.47 s（0 错误）→ 不弹框 |
| `Only Print Odd Pages` | 18,013 B |
| `Only Print Even Pages` | 16,621 B → 顺序不对 |
| 终态（最后一次上电以来） | printed_total 109,577；job_errors 0；write_retries 0 |

---

*文件：`docs/final-report.md`。日常使用看 §1；双面看 §1 末尾；排错看 §2。*

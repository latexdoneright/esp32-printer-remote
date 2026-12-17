/**
 * ESP32-S3 双模式 USB 桥接器 v6.0
 *
 * 模式1 - 打印模式：USB 打印机（USB Host）→ 网络打印（RAW 端口 9100）
 * 模式2 - 远控模式：BLE HID 键盘，网页虚拟键盘远程控制电脑
 *
 * 依赖库（库管理器安装）：
 *   - EspUsbHost            （USB Host，打印机类 0x07，走 vendor bulk 通道）
 *   - HijelHID_BLEKeyboard  （BLE HID 键盘，依赖 NimBLE-Arduino >= 2.3.8）
 *   - WebSockets (Markus Sattler)
 *   - ArduinoJson (Benoit Blanchon)
 *
 * 开发板：ESP32S3 Dev Module
 *   USB Mode           : Hardware CDC and JTAG（默认即可，OTG 口留给 Host）
 *   USB CDC On Boot    : Disabled
 *   Partition Scheme   : Default 4MB with spiffs
 *
 * 说明：ESP32-S3 只有一个 OTG 控制器，同一时刻只能做 Host 或 Device。
 *       本固件把 OTG 固定为 Host（接打印机），远控走蓝牙，因此不支持有线 HID。
 */

#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <HijelHID_BLEKeyboard.h>

// ====================== 芯片能力判定 ======================
// 只有带 USB OTG 控制器的芯片能做 USB Host，才能接打印机：
//   ESP32-S3 / ESP32-S2 / ESP32-P4  → 支持打印模式
//   ESP32-C6 / C3 / C2 / H2 / 经典 ESP32 → 只有 USB Serial/JTAG（设备侧），无法做 Host
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2) || \
    defined(CONFIG_IDF_TARGET_ESP32P4)
#define HAS_USB_HOST 1
#else
#define HAS_USB_HOST 0
#endif

#if HAS_USB_HOST
#include <EspUsbHost.h>
EspUsbHost usb;
#endif

// ====================== 配置 ======================
static const char *AP_SSID     = "ESP32-Bridge";
static const char *AP_PASSWORD = "12345678";
static const int   PRINT_PORT  = 9100;
static const int   WEB_PORT    = 80;
static const int   WS_PORT     = 81;
static const int   MAX_WIFI_NETWORKS = 5;

// ====================== 板级差异开关 ======================
// 0 = 老开发板（没有电池采样/状态灯，GPIO1/2 不占用）
// 1 = 自制 PrintBridge-S3 载板（hardware/ 目录里的板子）
//     板上 12V 经 100k/10k 分压到 GPIO1，状态灯 LED2 接 GPIO2
#ifndef BOARD_REV
#define BOARD_REV 0
#endif
#if BOARD_REV
#define PIN_VBAT 1
#define PIN_LED  2
#define VBAT_DIVIDER 11.0f  // (100k + 10k) / 10k
#endif

enum WorkMode { MODE_PRINTER = 0, MODE_REMOTE = 1 };

// ====================== 全局对象 ======================
Preferences prefs;
WebServer server(WEB_PORT);
WebSocketsServer webSocket(WS_PORT);
DNSServer dnsServer;
WiFiServer printServer(PRINT_PORT);

HijelHID_BLEKeyboard bleKeyboard("ESP32 Remote", "Espressif", 100);

// ====================== 运行状态 ======================
struct WiFiConfig { String ssid; String password; };
WiFiConfig savedNetworks[MAX_WIFI_NETWORKS];
int savedNetworkCount = 0;

bool netIsAP = false;
bool usbHostStarted = false;
volatile bool printerReady = false;
volatile uint8_t printerAddress = 0;
volatile uint8_t printerInterface = 0;
volatile bool bleReady = false;

WorkMode workMode = MODE_REMOTE;

bool ctrlPressed  = false;
bool altPressed   = false;
bool shiftPressed = false;
bool guiPressed   = false;

// 打印缓冲：8KB（原 2KB），吸收 WiFi 抖动、减少 USB 写入次数
static uint8_t printBuf[8192];

// ====================== WiFi 配置存取 ======================
static void loadWiFiConfigs() {
  savedNetworkCount = prefs.getInt("wifi_count", 0);
  if (savedNetworkCount > MAX_WIFI_NETWORKS) savedNetworkCount = MAX_WIFI_NETWORKS;
  for (int i = 0; i < savedNetworkCount; i++) {
    savedNetworks[i].ssid = prefs.getString(("wifi_" + String(i) + "_ssid").c_str(), "");
    savedNetworks[i].password = prefs.getString(("wifi_" + String(i) + "_pwd").c_str(), "");
  }
}

static void saveWiFiConfigs() {
  prefs.putInt("wifi_count", savedNetworkCount);
  for (int i = 0; i < savedNetworkCount; i++) {
    prefs.putString(("wifi_" + String(i) + "_ssid").c_str(), savedNetworks[i].ssid);
    prefs.putString(("wifi_" + String(i) + "_pwd").c_str(), savedNetworks[i].password);
  }
}

static void addWiFiNetwork(const String &ssid, const String &password) {
  if (ssid.length() == 0) return;
  for (int i = 0; i < savedNetworkCount; i++) {
    if (savedNetworks[i].ssid == ssid) {
      savedNetworks[i].password = password;
      saveWiFiConfigs();
      return;
    }
  }
  if (savedNetworkCount < MAX_WIFI_NETWORKS) {
    savedNetworks[savedNetworkCount].ssid = ssid;
    savedNetworks[savedNetworkCount].password = password;
    savedNetworkCount++;
    saveWiFiConfigs();
  }
}

static void clearAllWiFi() {
  savedNetworkCount = 0;
  saveWiFiConfigs();
}

// ====================== 网络 ======================
static void startAPMode() {
  // AP+STA 双模：热点照常开着，同时保留 STA，可以在后台继续尝试连回路由器，
  // 否则一旦开机时路由器还没起来，设备会永远卡在热点模式。
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  dnsServer.start(53, "*", WiFi.softAPIP());
  netIsAP = true;
  Serial.printf("[WiFi] AP mode, SSID=%s IP=%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

static bool tryConnectWiFi(int index) {
  if (index < 0 || index >= savedNetworkCount) return false;
  if (netIsAP) WiFi.mode(WIFI_AP_STA);  // 保持热点，不打断正在访问后台的人
  Serial.printf("[WiFi] trying '%s' ...\n", savedNetworks[index].ssid.c_str());
  WiFi.begin(savedNetworks[index].ssid.c_str(), savedNetworks[index].password.c_str());
  unsigned long start = millis();
  int lastStatus = -1;
  while (millis() - start < 15000) {
    int st = (int)WiFi.status();
    if (st != lastStatus) {
      lastStatus = st;
      Serial.printf("[WiFi]   status=%d after %lums\n", st, (unsigned long)(millis() - start));
    }
    if (WiFi.status() == WL_CONNECTED) {
      if (netIsAP) {
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        netIsAP = false;
        WiFi.mode(WIFI_STA);
      }
      Serial.printf("[WiFi] Connected %s IP=%s\n", savedNetworks[index].ssid.c_str(),
                    WiFi.localIP().toString().c_str());
      return true;
    }
    delay(200);
  }
  WiFi.disconnect(true);
  return false;
}

static void connectToBestWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  // 启动时扫一遍，方便在串口里确认目标 SSID 到底在不在、信号多强
  int scanned = WiFi.scanNetworks(false, true);
  Serial.printf("[WiFi] scan found %d networks\n", scanned);
  for (int i = 0; i < scanned && i < 12; i++) {
    Serial.printf("[WiFi]   '%s' rssi=%d ch=%d enc=%d\n", WiFi.SSID(i).c_str(), (int)WiFi.RSSI(i),
                  (int)WiFi.channel(i), (int)WiFi.encryptionType(i));
  }
  WiFi.scanDelete();

  if (savedNetworkCount > 0) {
    for (int i = 0; i < savedNetworkCount; i++) {
      if (tryConnectWiFi(i)) return;
    }
  }
  startAPMode();
}

static String currentIP() {
  if (!netIsAP && WiFi.status() == WL_CONNECTED) return WiFi.localIP().toString();
  return WiFi.softAPIP().toString();
}

static String currentSSID() {
  if (!netIsAP && WiFi.status() == WL_CONNECTED) return WiFi.SSID();
  return String(AP_SSID);
}

// ====================== USB 打印机 ======================
volatile uint16_t printerVid = 0;
volatile uint16_t printerPid = 0;
volatile uint8_t  printerEpOut = 0;
volatile uint8_t  printerMatchBy = 0;  // 1=printer class 0x07, 2=vendor bulk fallback
static volatile bool forceRescan = false;
volatile uint32_t usbConnectEvents = 0;
volatile uint32_t usbDisconnectEvents = 0;
volatile uint16_t lastConnectVid = 0;
volatile uint16_t lastConnectPid = 0;

#if HAS_USB_HOST

static void onPrinterConnected(uint8_t address, uint8_t interfaceNumber, uint16_t vid, uint16_t pid,
                               uint8_t matchBy) {
  Serial.printf("[USB] printer opened addr=%u if=%u vid=%04x pid=%04x by=%u\n", address,
                interfaceNumber, vid, pid, matchBy);
  printerVid = vid;
  printerPid = pid;
  printerMatchBy = matchBy;
  printerAddress = address;
  printerInterface = interfaceNumber;
  printerEpOut = usb.vendorOutEndpoint(address);
  printerReady = true;
}

// 找打印机：先按 Printer 类 0x07 精确匹配；找不到再退化为“任何有 bulk OUT 的接口”。
// 有些 HP 主机型打印机/DOT4 设备会把自己标成厂商自定义类，只认 0x07 会漏掉。
static bool openIfPrinterInterface(uint8_t address, const EspUsbHostInterfaceInfo &intf,
                                  uint16_t vid, uint16_t pid, uint8_t matchBy) {
  if (!usb.vendorOpen(address, intf.number, ESP_USB_HOST_VENDOR_READ_ON_DEMAND)) return false;

  // 打印机是字节流：长度恰为 MPS 倍数时补一个 ZLP，让设备知道传输结束
  usb.vendorSetAutoZlp(true, address);

  // 诊断：打印机类的两个标准请求（HP 主机型打印机通过 GET_PORT_STATUS 报告缺纸/错误）
  uint8_t idbuf[128] = {0};
  size_t idlen = 0;
  bool idOk = usb.vendorControlTransfer(0xA1, 0x00, 0, (uint16_t)(intf.number << 8),
                                        idbuf, sizeof(idbuf), &idlen, address, 1000);
  Serial.printf("[USB] GET_DEVICE_ID ok=%d len=%u\n", (int)idOk, (unsigned)idlen);
  if (idOk && idlen > 0) {
    char s[65];
    size_t n = idlen < 64 ? idlen : 64;
    for (size_t k = 0; k < n; k++) s[k] = (idbuf[k] >= 32 && idbuf[k] < 127) ? (char)idbuf[k] : '.';
    s[n] = 0;
    Serial.printf("[USB] device id: %s\n", s);
  }
  uint8_t pstat = 0;
  size_t pstatLen = 0;
  bool psOk = usb.vendorControlTransfer(0xA1, 0x01, 0, (uint16_t)(intf.number << 8),
                                        &pstat, 1, &pstatLen, address, 1000);
  Serial.printf("[USB] GET_PORT_STATUS ok=%d len=%u val=0x%02x\n", (int)psOk,
                (unsigned)pstatLen, (unsigned)pstat);

  onPrinterConnected(address, intf.number, vid, pid, matchBy);
  return true;
}

static bool hasBulkOut(uint8_t address, uint8_t interfaceNumber) {
  EspUsbHostEndpointInfo eps[ESP_USB_HOST_MAX_ENDPOINTS];
  size_t count = usb.getEndpoints(address, eps, ESP_USB_HOST_MAX_ENDPOINTS);
  for (size_t i = 0; i < count; i++) {
    if (eps[i].interfaceNumber != interfaceNumber) continue;
    if ((eps[i].attributes & 0x03) == 0x02 && (eps[i].address & 0x80) == 0) return true;
  }
  return false;
}

static void scanForPrinter() {
  if (printerReady) return;

  EspUsbHostDeviceInfo devices[ESP_USB_HOST_MAX_DEVICES];
  size_t deviceCount = usb.getDevices(devices, ESP_USB_HOST_MAX_DEVICES);

  // pass 1: printer class 0x07
  for (size_t i = 0; i < deviceCount; i++) {
    EspUsbHostInterfaceInfo interfaces[ESP_USB_HOST_MAX_INTERFACES];
    size_t interfaceCount =
        usb.getInterfaces(devices[i].address, interfaces, ESP_USB_HOST_MAX_INTERFACES);
    for (size_t n = 0; n < interfaceCount; n++) {
      if (interfaces[n].interfaceClass != 0x07) continue;
      if (openIfPrinterInterface(devices[i].address, interfaces[n], devices[i].vid, devices[i].pid, 1))
        return;
      Serial.println("[USB] pass1 vendorOpen failed");
    }
  }

  // pass 2: 允许 printer(0x07) / per-interface(0x00) / vendor(0xff) 且有 bulk OUT 的接口。
  // 显式排除 U 盘(0x08)、HID(0x03)、CDC(0x02)、HUB(0x09) 等，
  // 否则 HP 的 Smart Install 虚拟 U 盘会被误当成打印机打开。
  for (size_t i = 0; i < deviceCount; i++) {
    EspUsbHostInterfaceInfo interfaces[ESP_USB_HOST_MAX_INTERFACES];
    size_t interfaceCount =
        usb.getInterfaces(devices[i].address, interfaces, ESP_USB_HOST_MAX_INTERFACES);
    for (size_t n = 0; n < interfaceCount; n++) {
      uint8_t cls = interfaces[n].interfaceClass;
      if (cls != 0x00 && cls != 0x07 && cls != 0xFF) continue;
      if (!hasBulkOut(devices[i].address, interfaces[n].number)) continue;
      if (openIfPrinterInterface(devices[i].address, interfaces[n], devices[i].vid, devices[i].pid, 2))
        return;
      Serial.println("[USB] pass2 vendorOpen failed");
    }
  }
}

static void startUsbHost() {
  if (usbHostStarted) return;

  usb.onDeviceConnected([](const EspUsbHostDeviceInfo &device) {
    Serial.printf("[USB] device connected addr=%u vid=%04x pid=%04x product=%s\n", device.address,
                  device.vid, device.pid, device.product);
    usbConnectEvents++;
    lastConnectVid = device.vid;
    lastConnectPid = device.pid;
    forceRescan = true;
  });

  usb.onDeviceDisconnected([](const EspUsbHostDeviceInfo &device) {
    Serial.printf("[USB] device disconnected addr=%u\n", device.address);
    usbDisconnectEvents++;
    if (printerReady && device.address == printerAddress) {
      printerReady = false;
      printerAddress = 0;
      printerInterface = 0;
      printerVid = 0;
      printerPid = 0;
      printerEpOut = 0;
      printerMatchBy = 0;
    }
    forceRescan = true;
  });

  usbHostStarted = usb.begin();
  Serial.println(usbHostStarted ? "[USB] host started" : "[USB] host start failed");
}

#else  // !HAS_USB_HOST

// 这颗芯片没有 USB OTG 控制器，做不了 USB Host：打印模式不可用，远控模式照常。
static void startUsbHost() {
  usbHostStarted = false;
  printerReady = false;
  Serial.println("[USB] this chip has no USB OTG host controller -> printer mode unavailable");
}

static void scanForPrinter() {}

#endif  // HAS_USB_HOST

// 打印模式：把 TCP 收到的原始数据（RAW/PDL）直接灌到打印机 bulk OUT
// 统计与重试：USB 写失败时最多重试 PRINT_WRITE_RETRIES 次；
// 注意 bulk OUT 传输是按事务进行的，若传输中途失败并重试，可能重复少量字节
// （这种情况下本页本来也会打歪，属于"坏了就坏"的场景，重试只对偶发错误有效）。
#define PRINT_WRITE_RETRIES 2

// 全速 USB bulk 的 MPS = 64 字节。单次传输不得超过 1 个 MPS（见下方 SG-DMA 说明）。
#define PRINT_USB_MPS 64

volatile uint32_t printedBytesTotal = 0;  // 开机以来累计转发字节
volatile uint32_t jobBytes = 0;           // 当前作业已转发字节
volatile uint32_t lastJobBytes = 0;       // 上一次作业字节数
volatile uint32_t writeRetries = 0;       // USB 写重试次数
volatile uint32_t jobErrors = 0;          // 失败的作业数
volatile bool jobActive = false;

// 把打印机 bulk IN 上的回传（PJL USTATUS 等）转发回 TCP 客户端。
// 以前这些数据只写串口日志就丢掉了；HP 驱动的"手动双面"翻页提示依赖这条反向通道，
// 所以现在原样写回同一条 TCP 连接。返回转发的字节数。
static size_t relayPrinterInToClient(WiFiClient &client, uint32_t waitMs) {
  size_t total = 0;
  uint32_t w = waitMs;
  for (int i = 0; i < 8; i++) {           // 一次回复可能分几包（128B 缓冲）
    uint8_t rbuf[128];
    size_t rlen = 0;
    bool rd = usb.vendorReadSync(rbuf, sizeof(rbuf), &rlen, w, printerAddress);
    if (!rd || rlen == 0) break;
    size_t sent = client.write(rbuf, rlen);
    Serial.printf("[Print] relay IN->TCP %u bytes (write=%u): ", (unsigned)rlen, (unsigned)sent);
    for (size_t k = 0; k < rlen && k < 96; k++)
      Serial.print((rbuf[k] >= 32 && rbuf[k] < 127) ? (char)rbuf[k] : '.');
    Serial.println();
    total += sent;
    w = 5;                                // 后续只快速看有没有更多
  }
  if (total == 0 && waitMs >= 100)
    Serial.printf("[Print] relay: no IN data after %u ms wait\n", (unsigned)waitMs);
  return total;
}

static void servePrintClient(WiFiClient &client) {
#if !HAS_USB_HOST
  Serial.println("[Print] printer mode not supported on this chip");
  client.stop();
  return;
#else
  Serial.printf("[Print] client %s\n", client.remoteIP().toString().c_str());
  unsigned long lastActivity = millis();
  unsigned long jobStart = millis();
  bool ok = true;
  jobBytes = 0;
  jobActive = true;
  server.handleClient();  // 打印期间保持网页可响应（轻量调用）

  while (client.connected()) {
    int available = client.available();
    if (available > 0) {
      int want = available > (int)sizeof(printBuf) ? (int)sizeof(printBuf) : available;
      int got = client.read(printBuf, want);
      if (got > 0) {
        Serial.printf("[Print] got %d bytes (avail=%d)\n", got, available);
        if (got <= 128) {                  // 小包多半是驱动的 PJL 查询 → 打出来看
          Serial.print("[Print] small block: ");
          for (int k = 0; k < got; k++) {
            char c = (char)printBuf[k];
            Serial.print((c >= 32 && c < 127) ? c : (c == '\r' ? ' ' : '.'));
          }
          Serial.println();
        }
        lastActivity = millis();
        if (!printerReady) {
          Serial.println("[Print] printer lost, abort job");
          ok = false;
          break;
        }
        // ESP32-S3 的 DWC2 USB 控制器在 SG-DMA 模式下有硅片 bug：
        // 单次 bulk OUT 传输若需要多个 DMA 描述符（即 > 1 个 MPS，全速下 64 字节），
        // 控制器会冻结，之后所有传输都超时（直到复位）。实测 8KB 写入后
        // 连 64 字节都失败，只有重新上电才恢复。
        // 对策：把数据切成 ≤ 1 个 MPS 的小块，逐块提交单描述符传输。
        // 参考：esphome-usbip-printer（HP LaserJet P1102w on ESP32-S3）的同一修复。
        bool written = true;
        int off = 0;
        while (off < got) {
          size_t chunk = (size_t)(got - off);
          if (chunk > PRINT_USB_MPS) chunk = PRINT_USB_MPS;
          bool chunkOk = false;
          for (int attempt = 0; attempt <= PRINT_WRITE_RETRIES && !chunkOk; attempt++) {
            if (usb.vendorWrite(printBuf + off, chunk, printerAddress)) {
              chunkOk = true;
            } else {
              writeRetries++;
              Serial.printf("[Print] bulk write failed (try %d/%d) len=%u off=%d err=%s\n",
                            attempt + 1, PRINT_WRITE_RETRIES + 1, (unsigned)chunk, off,
                            usb.lastErrorName());
              // 读走 bulk IN 上排队的状态回传，并转发给客户端，然后重试
              relayPrinterInToClient(client, 200);
              delay(20);
            }
          }
          if (!chunkOk) {
            written = false;
            break;
          }
          off += (int)chunk;
        }
        if (!written) {
          ok = false;
          Serial.println("[Print] bulk write failed after retries");
          break;
        }
        jobBytes += (uint32_t)got;
        printedBytesTotal += (uint32_t)got;
        // 每个 TCP 读块写完，把打印机回传（PJL USTATUS 等）转发回客户端。
        // 小块多半是驱动的 PJL 查询（@PJL INFO ...）→ 要等打印机回复，多等一会儿。
        relayPrinterInToClient(client, got <= 128 ? 400 : 25);
      }
      continue;
    }

    if (millis() - lastActivity > 15000) break;  // 空闲超时，防止连接卡死
    relayPrinterInToClient(client, 5);           // 空闲时也顺手转发回传
    server.handleClient();
    webSocket.loop();
    delay(2);
  }

  relayPrinterInToClient(client, 80);  // 收尾：把最后的状态回传也转出去
  client.stop();
  jobActive = false;
  lastJobBytes = jobBytes;
  if (!ok) jobErrors++;
  Serial.printf("[Print] job %s: %lu bytes in %lu ms\n", ok ? "done" : "ABORTED",
                (unsigned long)lastJobBytes, (unsigned long)(millis() - jobStart));
#endif
}

// ====================== BLE 键盘 ======================
static uint8_t buildModifiers() {
  uint8_t m = 0;
  if (ctrlPressed) m |= KEY_MOD_LCTRL;
  if (shiftPressed) m |= KEY_MOD_LSHIFT;
  if (altPressed) m |= KEY_MOD_LALT;
  if (guiPressed) m |= KEY_MOD_LGUI;
  return m;
}

struct KeyMapping { const char *name; uint8_t code; };
static const KeyMapping keyMap[] = {
    {"enter", KEY_RETURN}, {"space", KEY_SPACE}, {"tab", KEY_TAB}, {"esc", KEY_ESCAPE},
    {"backspace", KEY_BACKSPACE}, {"del", KEY_DELETE}, {"up", KEY_UP}, {"down", KEY_DOWN},
    {"left", KEY_LEFT}, {"right", KEY_RIGHT}, {"home", KEY_HOME}, {"end", KEY_END},
    {"pgup", KEY_PAGE_UP}, {"pgdn", KEY_PAGE_DOWN},
    {"f1", KEY_F1}, {"f2", KEY_F2}, {"f3", KEY_F3}, {"f4", KEY_F4},
    {"f5", KEY_F5}, {"f6", KEY_F6}, {"f7", KEY_F7}, {"f8", KEY_F8},
    {"f9", KEY_F9}, {"f10", KEY_F10}, {"f11", KEY_F11}, {"f12", KEY_F12},
};
static const int keyMapSize = (int)(sizeof(keyMap) / sizeof(keyMap[0]));

static void sendKeyByName(const char *name) {
  for (int i = 0; i < keyMapSize; i++) {
    if (strcmp(name, keyMap[i].name) == 0) {
      bleKeyboard.tap(keyMap[i].code, buildModifiers());
      return;
    }
  }
}

// 单字符（含大小写、数字、常用标点）
static void sendCharAscii(char c) {
  if (c >= 'a' && c <= 'z') {
    bleKeyboard.tap((uint8_t)(KEY_A + (c - 'a')), buildModifiers());
    return;
  }
  if (c >= 'A' && c <= 'Z') {
    bleKeyboard.tap((uint8_t)(KEY_A + (c - 'A')), (uint8_t)(buildModifiers() | KEY_MOD_LSHIFT));
    return;
  }
  if (c >= '1' && c <= '9') {
    bleKeyboard.tap((uint8_t)(KEY_1 + (c - '1')), buildModifiers());
    return;
  }
  switch (c) {
    case '0': bleKeyboard.tap(KEY_0, buildModifiers()); break;
    case ' ': bleKeyboard.tap(KEY_SPACE, buildModifiers()); break;
    case '\n': bleKeyboard.tap(KEY_RETURN, buildModifiers()); break;
    case '\t': bleKeyboard.tap(KEY_TAB, buildModifiers()); break;
    case '.': bleKeyboard.tap(KEY_DOT, buildModifiers()); break;
    case ',': bleKeyboard.tap(KEY_COMMA, buildModifiers()); break;
    case ';': bleKeyboard.tap(KEY_SEMICOLON, buildModifiers()); break;
    case ':': bleKeyboard.tap(KEY_SEMICOLON, (uint8_t)(buildModifiers() | KEY_MOD_LSHIFT)); break;
    case '\'': bleKeyboard.tap(KEY_APOSTROPHE, buildModifiers()); break;
    case '"': bleKeyboard.tap(KEY_APOSTROPHE, (uint8_t)(buildModifiers() | KEY_MOD_LSHIFT)); break;
    case '/': bleKeyboard.tap(KEY_SLASH, buildModifiers()); break;
    case '?': bleKeyboard.tap(KEY_SLASH, (uint8_t)(buildModifiers() | KEY_MOD_LSHIFT)); break;
    case '-': bleKeyboard.tap(KEY_MINUS, buildModifiers()); break;
    case '=': bleKeyboard.tap(KEY_EQUAL, buildModifiers()); break;
    case '[': bleKeyboard.tap(KEY_LEFTBRACE, buildModifiers()); break;
    case ']': bleKeyboard.tap(KEY_RIGHTBRACE, buildModifiers()); break;
    case '\\': bleKeyboard.tap(KEY_BACKSLASH, buildModifiers()); break;
    case '`': bleKeyboard.tap(KEY_GRAVE, buildModifiers()); break;
    default: break;
  }
}

static void sendTextString(const char *str) {
  for (const char *p = str; *p; p++) {
    sendCharAscii(*p);
    delay(10);
  }
}

static void initBleKeyboard() {
  bleKeyboard.setLogLevel(HIDLogLevel::Normal);
  bleKeyboard.begin();
  bleReady = true;
  Serial.println("[BLE] keyboard started, name = ESP32 Remote");
}

// ====================== WebSocket 命令 ======================
static void onWebSocketEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  if (type != WStype_TEXT) return;
  if (workMode != MODE_REMOTE) return;

  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) return;

  const char *cmdType = doc["type"] | "";

  if (strcmp(cmdType, "key") == 0) {
    sendKeyByName(doc["key"] | "");
  } else if (strcmp(cmdType, "char") == 0) {
    const char *ch = doc["char"] | "";
    if (ch[0] && !ch[1]) sendCharAscii(ch[0]);
  } else if (strcmp(cmdType, "text") == 0) {
    sendTextString(doc["text"] | "");
  } else if (strcmp(cmdType, "modifier") == 0) {
    const char *mod = doc["modifier"] | "";
    bool pressed = doc["pressed"] | false;
    if (strcmp(mod, "ctrl") == 0) ctrlPressed = pressed;
    else if (strcmp(mod, "alt") == 0) altPressed = pressed;
    else if (strcmp(mod, "shift") == 0) shiftPressed = pressed;
    else if (strcmp(mod, "gui") == 0) guiPressed = pressed;
  } else if (strcmp(cmdType, "combined") == 0) {
    const char *key = doc["key"] | "";
    uint8_t code = 0;
    if (strcmp(key, "a") == 0) code = KEY_A;
    else if (strcmp(key, "c") == 0) code = KEY_C;
    else if (strcmp(key, "v") == 0) code = KEY_V;
    else if (strcmp(key, "x") == 0) code = KEY_X;
    else if (strcmp(key, "z") == 0) code = KEY_Z;
    else if (strcmp(key, "r") == 0) code = KEY_R;
    if (code) bleKeyboard.tap(code, buildModifiers());
  } else if (strcmp(cmdType, "media") == 0) {
    const char *media = doc["media"] | "";
    if (strcmp(media, "volup") == 0) bleKeyboard.tap(MEDIA_VOLUME_UP);
    else if (strcmp(media, "voldown") == 0) bleKeyboard.tap(MEDIA_VOLUME_DOWN);
    else if (strcmp(media, "mute") == 0) bleKeyboard.tap(MEDIA_MUTE);
    else if (strcmp(media, "playpause") == 0) bleKeyboard.tap(MEDIA_PLAY_PAUSE);
    else if (strcmp(media, "next") == 0) bleKeyboard.tap(MEDIA_NEXT_TRACK);
    else if (strcmp(media, "prev") == 0) bleKeyboard.tap(MEDIA_PREV_TRACK);
  }
}

// ====================== 网页 ======================
#include "web_page.h"

static void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", PAGE_HTML);
  });

  server.on("/api/status", HTTP_GET, []() {
    JsonDocument doc;
    doc["mode"] = (workMode == MODE_PRINTER) ? "printer" : "remote";
    doc["printer_ready"] = (bool)printerReady;
    doc["usb_host_supported"] = (bool)HAS_USB_HOST;
    doc["ble_connected"] = bleReady && bleKeyboard.isConnected();
    doc["ip"] = currentIP();
    doc["ssid"] = currentSSID();
    doc["heap"] = ESP.getFreeHeap();
    doc["job_active"] = (bool)jobActive;
    doc["job_bytes"] = (uint32_t)jobBytes;
    doc["last_job_bytes"] = (uint32_t)lastJobBytes;
    doc["printed_total"] = (uint32_t)printedBytesTotal;
    doc["job_errors"] = (uint32_t)jobErrors;
#if BOARD_REV
    doc["board_rev"] = BOARD_REV;
    doc["battery_v"] = (int)(analogReadMilliVolts(PIN_VBAT) * VBAT_DIVIDER);  // mV
#endif
    String payload;
    serializeJson(doc, payload);
    server.send(200, "application/json", payload);
  });

  // 诊断：USB 总线上到底有没有设备、接口/端点长什么样
  server.on("/api/diag", HTTP_GET, []() {
    JsonDocument doc;
    doc["usb_host_supported"] = (bool)HAS_USB_HOST;
    doc["usb_host_started"] = usbHostStarted;
    doc["printer_ready"] = (bool)printerReady;
    doc["printer_addr"] = (int)printerAddress;
    doc["printer_if"] = (int)printerInterface;
    doc["matched_by"] = (int)printerMatchBy;
    doc["bulk_out_ep"] = (int)printerEpOut;
    char vidpid[16];
    snprintf(vidpid, sizeof(vidpid), "%04x:%04x", (unsigned)printerVid, (unsigned)printerPid);
    doc["printer_vidpid"] = vidpid;
    doc["connect_events"] = (uint32_t)usbConnectEvents;
    doc["disconnect_events"] = (uint32_t)usbDisconnectEvents;
    doc["printed_total"] = (uint32_t)printedBytesTotal;
    doc["last_job_bytes"] = (uint32_t)lastJobBytes;
    doc["write_retries"] = (uint32_t)writeRetries;
    doc["job_errors"] = (uint32_t)jobErrors;
    char lastId[16];
    snprintf(lastId, sizeof(lastId), "%04x:%04x", (unsigned)lastConnectVid, (unsigned)lastConnectPid);
    doc["last_connect_vidpid"] = lastId;

#if HAS_USB_HOST
    forceRescan = true;
    EspUsbHostDeviceInfo devices[ESP_USB_HOST_MAX_DEVICES];
    size_t deviceCount = usb.getDevices(devices, ESP_USB_HOST_MAX_DEVICES);
    doc["max_devices"] = (int)ESP_USB_HOST_MAX_DEVICES;
    doc["device_count"] = (int)deviceCount;

    JsonArray devs = doc["devices"].to<JsonArray>();
    for (size_t i = 0; i < deviceCount; i++) {
      JsonObject d = devs.add<JsonObject>();
      char id[16];
      snprintf(id, sizeof(id), "%04x:%04x", devices[i].vid, devices[i].pid);
      d["addr"] = (int)devices[i].address;
      d["vidpid"] = id;
      d["product"] = devices[i].product ? devices[i].product : "";
      d["manufacturer"] = devices[i].manufacturer ? devices[i].manufacturer : "";
      d["dev_class"] = (int)devices[i].deviceClass;

      JsonArray intfs = d["interfaces"].to<JsonArray>();
      EspUsbHostInterfaceInfo interfaces[ESP_USB_HOST_MAX_INTERFACES];
      size_t interfaceCount =
          usb.getInterfaces(devices[i].address, interfaces, ESP_USB_HOST_MAX_INTERFACES);
      for (size_t n = 0; n < interfaceCount; n++) {
        JsonObject it = intfs.add<JsonObject>();
        it["num"] = (int)interfaces[n].number;
        it["class"] = (int)interfaces[n].interfaceClass;
        it["subclass"] = (int)interfaces[n].interfaceSubClass;
        it["proto"] = (int)interfaces[n].interfaceProtocol;
        it["claimed"] = interfaces[n].claimed;
        it["claim_result"] = (int)interfaces[n].claimResult;

        JsonArray eps = it["endpoints"].to<JsonArray>();
        EspUsbHostEndpointInfo epinfo[ESP_USB_HOST_MAX_ENDPOINTS];
        size_t epCount = usb.getEndpoints(devices[i].address, epinfo, ESP_USB_HOST_MAX_ENDPOINTS);
        for (size_t e = 0; e < epCount; e++) {
          if (epinfo[e].interfaceNumber != interfaces[n].number) continue;
          JsonObject eo = eps.add<JsonObject>();
          char addr[8];
          snprintf(addr, sizeof(addr), "0x%02x", epinfo[e].address);
          eo["addr"] = addr;
          eo["attr"] = (int)(epinfo[e].attributes & 0x03);
          eo["mps"] = (int)epinfo[e].maxPacketSize;
        }
      }
    }
#else
    doc["max_devices"] = 0;
    doc["device_count"] = 0;
    doc["devices"].to<JsonArray>();
    doc["note"] = "no USB OTG host controller on this chip";
#endif

    String payload;
    serializeJson(doc, payload);
    server.send(200, "application/json", payload);
  });

  // 手动重新扫描打印机（拔插后不想等自动扫描时用）
  server.on("/api/printer/reconnect", HTTP_GET, []() {
    printerReady = false;
    forceRescan = true;
    server.send(200, "application/json", "{\"status\":\"ok\"}");
  });

  server.on("/api/mode", HTTP_GET, []() {
    String mode = server.arg("mode");
    if (mode == "printer") {
      workMode = MODE_PRINTER;
      prefs.putInt("work_mode", (int)MODE_PRINTER);
      server.send(200, "application/json", "{\"status\":\"ok\"}");
    } else if (mode == "remote") {
      workMode = MODE_REMOTE;
      prefs.putInt("work_mode", (int)MODE_REMOTE);
      server.send(200, "application/json", "{\"status\":\"ok\"}");
    } else {
      server.send(400, "application/json", "{\"status\":\"error\"}");
    }
  });

  server.on("/api/networks", HTTP_GET, []() {
    int found = WiFi.scanNetworks(false, true);
    if (found < 0) found = 0;
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < found && i < 30; i++) {
      JsonObject obj = arr.add<JsonObject>();
      obj["ssid"] = WiFi.SSID(i);
      obj["rssi"] = WiFi.RSSI(i);
    }
    WiFi.scanDelete();
    String payload;
    serializeJson(arr, payload);
    server.send(200, "application/json", payload);
  });

  server.on("/api/wifi/add", HTTP_POST, []() {
    if (server.hasArg("plain")) {
      JsonDocument doc;
      if (!deserializeJson(doc, server.arg("plain"))) {
        String ssid = doc["ssid"].as<String>();
        String pwd = doc["password"].as<String>();
        if (ssid.length() > 0) {
          addWiFiNetwork(ssid, pwd);
          server.send(200, "application/json", "{\"status\":\"ok\"}");
          return;
        }
      }
    }
    server.send(400, "application/json", "{\"status\":\"error\"}");
  });

  server.on("/api/wifi/clear", HTTP_GET, []() {
    clearAllWiFi();
    server.send(200, "application/json", "{\"status\":\"ok\"}");
  });

  server.on("/api/reboot", HTTP_GET, []() {
    server.send(200, "application/json", "{\"status\":\"rebooting\"}");
    delay(200);
    ESP.restart();
  });

  server.begin();
  Serial.println("[Web] server started");
}

// ====================== 生命周期 ======================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32-S3 Dual Mode Bridge v6.0 ===");
  // 打开 USB Host 相关日志（WARN 级），排查 bulk 传输问题时能看到 HCD/库的告警
  esp_log_level_set("EspUsbHost", ESP_LOG_WARN);
  esp_log_level_set("USB_HOST", ESP_LOG_WARN);
  esp_log_level_set("HCD", ESP_LOG_WARN);

  prefs.begin("usb_bridge", false);
  loadWiFiConfigs();
#if BOARD_REV
  pinMode(PIN_LED, OUTPUT);
  Serial.printf("[HW] board rev %d, battery=%.2fV\n", BOARD_REV,
                analogReadMilliVolts(PIN_VBAT) * VBAT_DIVIDER / 1000.0f);
#endif
  Serial.printf("[WiFi] saved networks = %d\n", savedNetworkCount);
  for (int i = 0; i < savedNetworkCount; i++) {
    Serial.printf("[WiFi]   saved[%d] ssid='%s' pwLen=%u\n", i, savedNetworks[i].ssid.c_str(),
                  (unsigned)savedNetworks[i].password.length());
  }
  workMode = (prefs.getInt("work_mode", (int)MODE_REMOTE) == (int)MODE_PRINTER) ? MODE_PRINTER
                                                                              : MODE_REMOTE;

  startUsbHost();
  initBleKeyboard();

  connectToBestWiFi();

  // mDNS：IP 变了也能用 http://esp32printer.local 访问
  if (MDNS.begin("esp32printer")) {
    MDNS.addService("http", "tcp", WEB_PORT);
    Serial.println("[mDNS] http://esp32printer.local");
  }

  setupWebServer();
  webSocket.begin();
  webSocket.onEvent(onWebSocketEvent);
  printServer.begin();

  Serial.printf("[INIT] ready, IP=%s heap=%u\n", currentIP().c_str(), (unsigned)ESP.getFreeHeap());
}

void loop() {
  if (netIsAP) dnsServer.processNextRequest();

  server.handleClient();
  webSocket.loop();

  if (usbHostStarted && !printerReady) {
    static unsigned long lastScan = 0;
    if (forceRescan || millis() - lastScan > 3000) {
      lastScan = millis();
      forceRescan = false;
      scanForPrinter();
    }
  }

  WiFiClient client = printServer.available();
  if (client) {
    if (printerReady) {
      servePrintClient(client);
    } else {
      Serial.println("[Print] no printer, dropping connection");
      client.stop();
    }
  }

  // 打印/配对后偶尔清理一下断开的 WebSocket 客户端
  static unsigned long lastTick = 0;
  if (millis() - lastTick > 5000) {
    lastTick = millis();
    if (!netIsAP && WiFi.status() != WL_CONNECTED) {
      Serial.println("[WiFi] lost connection, reconnecting");
      connectToBestWiFi();
    }
  }

  // 卡在热点模式时，后台每隔 30 秒再试着连回已保存的 WiFi（不让设备永久停在 AP）
  if (netIsAP && savedNetworkCount > 0) {
    static unsigned long lastApRetry = 0;
    if (millis() - lastApRetry > 30000) {
      lastApRetry = millis();
      Serial.println("[WiFi] AP mode: retrying saved networks");
      for (int i = 0; i < savedNetworkCount && netIsAP; i++) {
        if (tryConnectWiFi(i)) break;
      }
    }
  }

#if BOARD_REV
  // 状态灯：打印机就绪常亮，未就绪 1Hz 慢闪，配网/AP 模式 4Hz 快闪
  {
    static unsigned long lastBlink = 0;
    static bool ledOn = false;
    unsigned long interval = printerReady ? 0 : (netIsAP ? 125 : 500);
    if (interval == 0) {
      digitalWrite(PIN_LED, HIGH);
      ledOn = true;
    } else if (millis() - lastBlink > interval) {
      lastBlink = millis();
      ledOn = !ledOn;
      digitalWrite(PIN_LED, ledOn ? HIGH : LOW);
    }
  }
#endif

  delay(5);
}

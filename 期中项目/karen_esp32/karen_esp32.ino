/*
 * 凯伦 v3 —— 经典 ESP32（DevKit V1 / 30 针）+ 0.96" I2C OLED
 *
 * 注意：这不是 ESP32-S3！GPIO6~11 被 Flash 占用，不能用。
 *
 * 屏幕：SSD1306 0.96" OLED，4 针 I2C（GND VCC SCL SDA）
 * 麦克风：INMP441 (I2S)
 * 功放：MAX98357A + 喇叭 (I2S)
 *
 * ESP32 只负责：录音 / 表情 / 放音
 * 电脑负责：语音识别、大模型、语音合成（电脑端 app.py）
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <driver/i2s.h>
#include <math.h>

// ======================= 改这三行 =======================
const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char *SERVER    = "http://YOUR_SERVER_IP:8000";   // 电脑 IP + 端口
// =======================================================

// ----------------------- 引脚（经典 ESP32 DevKit V1） -----------------------
#define PIN_SDA   21    // OLED SDA（D21）
#define PIN_SCL   22    // OLED SCL（D22）

#define PIN_BCLK  26    // 麦克风 SCK + 功放 BCLK（D26）
#define PIN_LRCK  25    // 麦克风 WS  + 功放 LRCK（D25）
#define PIN_DIN   27    // -> 功放 DIN（D27）
#define PIN_SD    32    // <- 麦克风 SD（D32）

#define PIN_BTN   4     // 按键 OUT（D4）

// 按键电平：带安装孔的红帽模块（按下低电平）→ 0
//            裸按键接 GND（内部上拉）      → 0
//            按下高电平的老款模块          → 1
#define BTN_ACTIVE_HIGH 0

// 没接按键时的调试开关：1 = 每 15 秒自动触发一次对话
// 正式使用前改回 0
#define AUTO_TEST 0

#define SAMPLE_RATE 16000
#define REC_SEC     2
#define REC_MAX     (SAMPLE_RATE * REC_SEC)

// 如果你的屏是 128x32 的，把下面这行换成 U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, /*clock=*/PIN_SCL, /*data=*/PIN_SDA);

enum Mode { IDLE, LISTEN, THINK, SPEAK, SORRY };
Mode mode = IDLE;

uint8_t *wavBuf = nullptr;
bool     blinking = false;
uint32_t lastBlink = 0, blinkAt = 0;
bool     btnPrev = false;
uint32_t btnAt = 0;
uint32_t lastAuto = 0;
float    mouthPhase = 0;

// ----------------------- 表情（128x64 单色） -----------------------
void drawEyes(int dy, bool blink, bool xEyes) {
  if (xEyes) {
    u8g2.drawLine(31, 14 + dy, 57, 34 + dy);
    u8g2.drawLine(57, 14 + dy, 31, 34 + dy);
    u8g2.drawLine(71, 14 + dy, 97, 34 + dy);
    u8g2.drawLine(97, 14 + dy, 71, 34 + dy);
    return;
  }
  if (blink) {
    u8g2.drawBox(31, 24 + dy, 26, 3);
    u8g2.drawBox(71, 24 + dy, 26, 3);
  } else {
    u8g2.drawDisc(44, 25 + dy, 13);
    u8g2.drawDisc(84, 25 + dy, 13);
  }
}

void render() {
  uint32_t now = millis();

  if (!blinking && now - lastBlink > 3200) { blinking = true; blinkAt = now; }
  if (blinking && now - blinkAt > 140)     { blinking = false; lastBlink = now; }

  u8g2.clearBuffer();

  int dy = (int)(sinf(now / 700.0f) * 1.5f);

  switch (mode) {
    case SORRY:
      drawEyes(dy, false, true);
      break;

    case THINK: {
      drawEyes(dy - 2, false, false);
      for (int i = 0; i < 3; i++) {
        float a = now / 240.0f + i * 2.094f;
        u8g2.drawDisc(52 + i * 12, 55 + (int)(sinf(a) * 2), 2);
      }
      break;
    }

    case SPEAK: {
      drawEyes(dy, false, false);
      mouthPhase = now / 90.0f;
      for (int i = 0; i < 5; i++) {
        int h = 5 + (int)(9 * fabsf(sinf(mouthPhase + i * 0.9f)));
        int x = 44 + i * 10;
        u8g2.drawRBox(x, 55 - h / 2, 6, h, 2);
      }
      break;
    }

    case LISTEN: {
      drawEyes(dy, blinking, false);
      for (int i = 0; i < 3; i++) {
        int r = 1 + (int)(2 * fabsf(sinf(now / 280.0f + i)));
        u8g2.drawDisc(52 + i * 12, 55, r);
      }
      break;
    }

    default:
      drawEyes(dy, blinking, false);
      break;
  }

  u8g2.sendBuffer();
}

void setMode(Mode m) {
  mode = m;
  render();
}

// ----------------------- I2S -----------------------
void stopI2S() {
  i2s_driver_uninstall(I2S_NUM_0);
}

void startRx() {
  stopI2S();
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_32BIT;   // 24bit 数据右对齐在低 24 位
  cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;   // 立体声读，录音时自动选有信号的声道
  cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count        = 8;
  cfg.dma_buf_len          = 256;
  cfg.use_apll             = false;
  cfg.tx_desc_auto_clear   = false;
  cfg.fixed_mclk           = 0;

  i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);

  i2s_pin_config_t pins = {};
  pins.bck_io_num   = PIN_BCLK;
  pins.ws_io_num    = PIN_LRCK;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num  = PIN_SD;
  i2s_set_pin(I2S_NUM_0, &pins);
}

void startTx() {
  stopI2S();
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count        = 8;
  cfg.dma_buf_len          = 256;
  cfg.use_apll             = false;
  cfg.tx_desc_auto_clear   = true;
  cfg.fixed_mclk           = 0;

  i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);

  i2s_pin_config_t pins = {};
  pins.bck_io_num   = PIN_BCLK;
  pins.ws_io_num    = PIN_LRCK;
  pins.data_out_num = PIN_DIN;
  pins.data_in_num  = I2S_PIN_NO_CHANGE;
  i2s_set_pin(I2S_NUM_0, &pins);
}

bool recordAudio(size_t *outBytes) {
  startRx();
  int16_t *dst = (int16_t *)(wavBuf + 44);
  size_t got = 0;
  uint32_t lastDraw = 0;
  static int32_t raw[256];
  int32_t dc = 0;                 // 慢速跟踪的直流分量

  while (got < REC_MAX) {
    size_t br = 0;
    if (i2s_read(I2S_NUM_0, raw, sizeof(raw), &br, pdMS_TO_TICKS(200)) != ESP_OK) break;
    size_t n = br / sizeof(int32_t);
    for (size_t i = 0; i + 1 < n && got < REC_MAX; i += 2) {
      int32_t v = raw[i + 1] >> 12;      // 右声道，还原到 16 位量级
      dc += (v - dc) >> 6;               // 跟踪直流
      int32_t s = v - dc;                // 去直流，避免削顶
      if (s > 32767) s = 32767;
      if (s < -32768) s = -32768;
      dst[got++] = (int16_t)s;
    }
    if (millis() - lastDraw > 90) { render(); lastDraw = millis(); }
  }

  stopI2S();
  *outBytes = got * 2;
  return got > SAMPLE_RATE / 2;
}

// ----------------------- WAV / HTTP -----------------------
void writeWavHeader(uint8_t *h, uint32_t dataBytes) {
  uint32_t fileSize = dataBytes + 36;
  uint32_t byteRate = SAMPLE_RATE * 2;
  uint32_t fmtSize = 16;
  uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
  uint32_t sr = SAMPLE_RATE;

  memcpy(h + 0,  "RIFF", 4);
  memcpy(h + 4,  &fileSize, 4);
  memcpy(h + 8,  "WAVEfmt ", 8);
  memcpy(h + 16, &fmtSize, 4);
  memcpy(h + 20, &fmt, 2);
  memcpy(h + 22, &ch, 2);
  memcpy(h + 24, &sr, 4);
  memcpy(h + 28, &byteRate, 4);
  memcpy(h + 32, &align, 2);
  memcpy(h + 34, &bits, 2);
  memcpy(h + 36, "data", 4);
  memcpy(h + 40, &dataBytes, 4);
}

bool uploadAudio(size_t dataBytes, String &urlOut) {
  writeWavHeader(wavBuf, dataBytes);

  HTTPClient http;
  http.setTimeout(60000);
  if (!http.begin(String(SERVER) + "/chat")) return false;
  http.addHeader("Content-Type", "audio/wav");
  int code = http.POST(wavBuf, dataBytes + 44);
  if (code != 200) {
    Serial.printf("上传失败 HTTP %d\n", code);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  // 手动取出返回 JSON 里的 "url" 字段，不用 ArduinoJson 库
  String u;
  int k = body.indexOf("\"url\"");
  if (k >= 0) {
    int colon = body.indexOf(':', k);
    int q1 = (colon >= 0) ? body.indexOf('"', colon) : -1;
    int q2 = (q1 >= 0) ? body.indexOf('"', q1 + 1) : -1;
    if (q1 >= 0 && q2 > q1) u = body.substring(q1 + 1, q2);
  }
  if (u.length() == 0) {
    Serial.printf("服务端返回异常: %s\n", body.c_str());
    return false;
  }
  urlOut = String(SERVER) + u;
  return true;
}

bool playUrl(const String &url) {
  HTTPClient http;
  http.setTimeout(30000);
  if (!http.begin(url)) return false;
  int code = http.GET();
  if (code != 200) {
    Serial.printf("下载语音失败 HTTP %d\n", code);
    http.end();
    return false;
  }
  WiFiClient *stream = http.getStreamPtr();

  uint8_t hdr[44];
  if (stream->readBytes(hdr, 44) != 44) { http.end(); return false; }

  startTx();

  static uint8_t  mono[1024];
  static int16_t  stereo[1024];
  uint32_t lastDraw = 0;

  while (stream->connected() || stream->available()) {
    if (!stream->available()) { delay(2); continue; }
    size_t want = (size_t)stream->available();
    if (want > sizeof(mono)) want = sizeof(mono);
    int n = stream->readBytes(mono, want);
    if (n <= 0) break;

    int frames = n / 2;
    for (int i = 0; i < frames; i++) {
      int32_t s = ((int16_t *)mono)[i] * 6 / 10;   // 音量降到 60%，防炸麦
      stereo[i * 2]     = (int16_t)s;
      stereo[i * 2 + 1] = (int16_t)s;
    }
    size_t written = 0;
    i2s_write(I2S_NUM_0, stereo, frames * 4, &written, pdMS_TO_TICKS(500));
    if (millis() - lastDraw > 80) { render(); lastDraw = millis(); }
  }

  delay(250);
  stopI2S();
  http.end();
  return true;
}

// ----------------------- 一次完整对话 -----------------------
void handleTalk() {
  if (WiFi.status() != WL_CONNECTED) {
    setMode(SORRY);
    delay(1200);
    setMode(IDLE);
    return;
  }

  setMode(LISTEN);
  size_t bytes = 0;
  if (!recordAudio(&bytes)) {
    Serial.println("没录到声音");
    setMode(SORRY);
    delay(1200);
    setMode(IDLE);
    return;
  }
  Serial.printf("录到 %u 字节\n", (unsigned)bytes);

  setMode(THINK);
  String url;
  if (!uploadAudio(bytes, url)) {
    setMode(SORRY);
    delay(1500);
    setMode(IDLE);
    return;
  }
  Serial.printf("语音地址 %s\n", url.c_str());

  setMode(SPEAK);
  playUrl(url);
  setMode(IDLE);
}

// ----------------------- 开机自检音 -----------------------
// 上电响一声“嘀”，听到就说明功放、I2S、喇叭这条链路是通的
void bootChime() {
  startTx();
  int16_t frame[512 * 2];
  const float twoPi = 6.2831853f;
  for (int b = 0; b < 8; b++) {
    for (int i = 0; i < 512; i++) {
      int16_t s = (int16_t)(6000 * sinf(twoPi * 880.0f * (b * 512 + i) / SAMPLE_RATE));
      frame[i * 2]     = s;
      frame[i * 2 + 1] = s;
    }
    size_t w = 0;
    i2s_write(I2S_NUM_0, frame, sizeof(frame), &w, pdMS_TO_TICKS(500));
  }
  delay(120);
  stopI2S();
}

// ----------------------- 初始化 -----------------------
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("WiFi 已连接，IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("WiFi 连接失败");
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);

#if BTN_ACTIVE_HIGH
  pinMode(PIN_BTN, INPUT);
#else
  pinMode(PIN_BTN, INPUT_PULLUP);
#endif

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);
  u8g2.begin();
  u8g2.setPowerSave(0);
  Serial.println("OLED 初始化完成");
  Serial.println("FW-VER: 2026-12-09 17:18 press-to-record");

  wavBuf = (uint8_t *)ps_malloc(44 + REC_MAX * 2);
  if (!wavBuf) {
    Serial.println("PSRAM 不可用，改用普通内存");
    wavBuf = (uint8_t *)malloc(44 + REC_MAX * 2);
  }
  if (!wavBuf) Serial.println("音频缓冲分配失败");

  setMode(IDLE);      // 先把脸画出来，别让屏幕黑着等 WiFi
  bootChime();

  connectWiFi();
  setMode(IDLE);
}

void loop() {
#if AUTO_TEST
  if (millis() - lastAuto > 15000) {
    lastAuto = millis();
    handleTalk();
  }
#endif

  bool pressed = BTN_ACTIVE_HIGH ? (digitalRead(PIN_BTN) == HIGH)
                                 : (digitalRead(PIN_BTN) == LOW);

  if (pressed && !btnPrev) {
    btnPrev = true;
    handleTalk();          // 按下就开始录音（说完再松开）
  } else if (!pressed) {
    btnPrev = false;
  }

  render();
  delay(40);
}

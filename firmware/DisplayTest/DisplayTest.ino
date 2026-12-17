// Phase 1: Waveshare 5.65" e-Paper Module (F), 600 x 448, seven colors.
#include <GxEPD2_7C.h>

#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
// Both HUZZAH boards. Use 3.3 V, DIN 13, CLK 14 and the resistors in HUZZAH8266.md.
constexpr uint8_t kCS = 2, kDC = 15, kReset = 16, kBusy = 12;
constexpr uint16_t kPageRows = 8;
#elif defined(ARDUINO_UNOWIFIR4)
// Confirm a 5 V-compatible driver board. DIN -> D11, CLK -> D13.
#include <r_flash_lp.h>
constexpr uint8_t kCS = 10, kDC = 9, kReset = 8, kBusy = 7;
constexpr uint16_t kPageRows = 16;
#else
#error "Select Arduino UNO R4 WiFi or Adafruit Feather HUZZAH ESP8266 (core 3.1.2)"
#endif

constexpr uint32_t kWaitMs = 180000;
static_assert(kWaitMs >= 180000 && kWaitMs % 30000 == 0, "Use 30 s steps, at least 3 min");
constexpr uint32_t kSetupTimeoutMs = 5000;
constexpr uint32_t kRefreshTimeoutMs = 45000;
constexpr uint8_t kFrames = 3;

// GxEPD2 logs timeouts but nextPage() doesn't return an error. Collect
// timings at the driver boundary, before the automatic power-off.
class BenchPanel : public GxEPD2_565c {
 public:
  BenchPanel() : GxEPD2_565c(kCS, kDC, kReset, kBusy) {
    _busy_timeout = kSetupTimeoutMs * 1000UL;  // GxEPD2 uses microseconds
  }

  using GxEPD2_565c::refresh;
  void refresh(bool partial = false) override {
    _busy_timeout = kRefreshTimeoutMs * 1000UL;
    const uint32_t start = millis();
    GxEPD2_565c::refresh(partial);
    refreshMs = millis() - start;
    _busy_timeout = kSetupTimeoutMs * 1000UL;
    // A full ACeP refresh takes seconds. A near-instant return can mean
    // the BUSY wire is open or tied high.
    refreshOK = refreshMs >= 1000 && refreshMs < kRefreshTimeoutMs &&
                digitalRead(kBusy) == HIGH;
  }

  void powerOff() override {
    // Waveshare epd5in65f waits for HIGH after refresh, LOW after 0x02.
    // Use the library's bounded wait with inverted polarity just for 0x02.
    const bool wasHigh = digitalRead(kBusy) == HIGH;
    _busy_level = HIGH;
    const uint32_t start = millis();
    GxEPD2_565c::powerOff();
    powerOffMs = millis() - start;
    powerOffOK = wasHigh && powerOffMs < kSetupTimeoutMs &&
                 digitalRead(kBusy) == LOW;
    _busy_level = LOW;
  }

  uint32_t refreshMs = 0, powerOffMs = 0;
  bool refreshOK = false, powerOffOK = false;
};

GxEPD2_7C<BenchPanel, kPageRows> display{BenchPanel()};
constexpr uint16_t kWidth = BenchPanel::WIDTH, kHeight = BenchPanel::HEIGHT;
static_assert(kWidth == 600 && kHeight == 448 && kHeight % kPageRows == 0,
              "The pattern requires a 600 x 448 panel with whole pages");

constexpr uint16_t kColors[] = {
  GxEPD_BLACK, GxEPD_WHITE, GxEPD_GREEN, GxEPD_BLUE,
  GxEPD_RED, GxEPD_YELLOW, GxEPD_ORANGE
};
constexpr const char* kNames[] = {
  "BLACK", "WHITE", "GREEN", "BLUE", "RED", "YELLOW", "ORANGE"
};

// All pages must see exactly the same drawing commands for a frame.
void drawPattern(uint8_t frame) {
  const uint16_t paper = frame == 2 ? GxEPD_BLACK : GxEPD_WHITE;
  const uint16_t ink = frame == 2 ? GxEPD_WHITE : GxEPD_BLACK;
  display.fillScreen(paper);
  display.drawRect(0, 0, kWidth, kHeight, ink);

  // Two continuous diagonals cross every page seam. Ticks mark the seams.
  display.drawLine(5, 0, 28, 447, ink);
  display.drawLine(594, 0, 571, 447, ink);
  for (int y = kPageRows; y < kHeight; y += kPageRows) {
    display.drawFastHLine(0, y, 5, ink);
    display.drawFastHLine(595, y, 5, ink);
  }

  display.setTextColor(ink);
  display.setTextSize(3);
  display.setCursor(41, 27);
  display.print("WAVESHARE 5.65 F    600 x 448");
  display.drawFastHLine(34, 68, 532, ink);
  display.setTextSize(6);
  display.setCursor(104, 88);
  display.print("FRAME ");
  display.print(frame);
  display.print(" / 3");

  // Shift all seven colors by two positions per frame to expose ghosting.
  display.setTextSize(2);
  for (int i = 0; i < 7; ++i) {
    const int x = 34 + i * 76;
    const int index = (i + 2 * (frame - 1)) % 7;
    display.drawRect(x, 156, 76, 144, ink);
    display.fillRect(x + 3, 159, 70, 138, kColors[index]);
    const char* label = kNames[index];
    display.setCursor(x + 38 - 6 * strlen(label), 311);
    display.print(label);
  }

  display.drawFastHLine(34, 350, 532, ink);
  for (int i = 0; i < kFrames; ++i) {
    const int x = 36 + i * 178;
    display.drawRect(x, 373, 172, 47, ink);
    if (i + 1 == frame) display.fillRect(x + 4, 377, 164, 39, ink);
  }
}

void reportTiming(const char* phase, uint32_t elapsed, bool ok) {
  Serial.print(phase);
  Serial.print(elapsed);
  Serial.println(ok ? " ms OK" : " ms FAULT");
}

bool showFrame(uint8_t frame) {
  Serial.print("Frame ");
  Serial.println(frame);
  const uint32_t start = millis();
  display.firstPage();  // wakes a hibernating panel and starts a new write
  const uint32_t setupMs = millis() - start;
  const bool ready = setupMs < kSetupTimeoutMs && digitalRead(kBusy) == HIGH;
  reportTiming("Init + power on: ", setupMs, ready);

  uint16_t pages = 0;
  if (ready) {
    do {
      drawPattern(frame);
      ++pages;
    } while (display.nextPage());  // one refresh, then powerOff()
    Serial.print("Pages sent: ");
    Serial.println(pages);
    reportTiming("Refresh: ", display.epd2.refreshMs, display.epd2.refreshOK);
  } else {
    display.powerOff();
  }
  reportTiming("Power off: ", display.epd2.powerOffMs, display.epd2.powerOffOK);
  delay(300);
  display.hibernate();
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  digitalWrite(kDC, LOW);
#endif
  delay(100);
  Serial.println("Sleep command sent.");
  return ready && pages == kHeight / kPageRows &&
         display.epd2.refreshOK && display.epd2.powerOffOK;
}

void waitForPanel() {
  // Also guard against an immediate refresh following a reset or reflash.
  for (uint32_t remaining = kWaitMs; remaining > 0; remaining -= 30000) {
    Serial.print("Next frame in ");
    Serial.print(remaining / 1000);
    Serial.println(" s");
    delay(30000);
  }
}

// Keep this sketch standalone. No network clock is available to date these frames.
bool invalidateDashboardHistory() {
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  // Invalidate just the two RTC words reserved by HAeInk/Huzzah8266History.h.
  uint32_t empty[2] = {}, verify[2];
  return ESP.rtcUserMemoryWrite(126, empty, sizeof(empty)) &&
         ESP.rtcUserMemoryRead(126, verify, sizeof(verify)) &&
         !verify[0] && !verify[1];
#else
  // Clear only the Uno completion block (see HAeInk/RefreshHistory.h).
  constexpr uint32_t address = 0x40101c00;
  static_assert(FLASH_BASE_ADDRESS + FLASH_TOTAL_SIZE == address + 1024 &&
                FLASH_BLOCK_SIZE == 1024, "Expected Uno R4 data flash geometry");
  flash_lp_instance_ctrl_t control{};
  flash_cfg_t config{};
  config.ipl = config.err_ipl = BSP_IRQ_DISABLED;
  config.irq = config.err_irq = FSP_INVALID_VECTOR;
  if (R_FLASH_LP_Open(&control, &config) != FSP_SUCCESS) return false;
  flash_result_t result;
  const bool cleared = R_FLASH_LP_Erase(&control, address, 1) == FSP_SUCCESS &&
      R_FLASH_LP_BlankCheck(&control, address, 1024, &result) == FSP_SUCCESS &&
      result == FLASH_RESULT_BLANK;
  return R_FLASH_LP_Close(&control) == FSP_SUCCESS && cleared;
#endif
}

void setup() {
  Serial.begin(115200);
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  Serial.println("Adafruit HUZZAH ESP8266 / 5.65 F display test");
  for (auto pin : {kCS, kReset}) {
    digitalWrite(pin, HIGH);
    pinMode(pin, OUTPUT);
  }
#else
  Serial.println("Uno R4 WiFi / 5.65 F display test");
#endif
  waitForPanel();
  if (!invalidateDashboardHistory()) {
    Serial.println("STOP: unable to clear dashboard refresh history.");
    return;
  }
  display.init(115200, true, 2, false, SPI, SPISettings(2000000, MSBFIRST, SPI_MODE0));
  display.setFullWindow();
  display.setTextWrap(false);
  for (uint8_t frame = 1; frame <= kFrames; ++frame) {
    if (frame > 1) waitForPanel();
    if (!showFrame(frame)) {
      Serial.println("STOP: check BUSY, wiring and supply before restarting.");
      return;
    }
  }
  Serial.println("DONE: inspect all three frames. Panel left asleep.");
}

void loop() {
  delay(1000);  // One test run per reset. No repeated refreshes.
}

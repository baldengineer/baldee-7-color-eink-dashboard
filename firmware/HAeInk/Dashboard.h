#pragma once

#include "DashboardState.h"
#include "FrameClimate.h"
#include "HeaderValues.h"
#include "WeatherIcon.h"
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

namespace dashboard {

constexpr auto& small = FreeSansBold9pt7b;
constexpr auto& body = FreeSans12pt7b;
constexpr auto& bold = FreeSansBold12pt7b;
constexpr auto& large = FreeSansBold18pt7b;
constexpr auto& jumbo = FreeSansBold24pt7b;

struct Bounds {
  int16_t x, y;
  uint16_t w, h;
};

inline Bounds measure(Adafruit_GFX& c, const GFXfont& font, const char* text, int scale = 1) {
  c.setFont(&font);
  c.setTextSize(scale);
  Bounds b;
  c.getTextBounds(text, 0, 0, &b.x, &b.y, &b.w, &b.h);
  return b;
}

enum class Align { Left, Center, Right };

// Align the visible ink, including negative side bearings. Bound unexpected
// strings to their cells.
inline void label(Adafruit_GFX& c, const GFXfont& font, const char* text, int x, int baseline,
                  uint16_t color = GxEPD_BLACK, Align align = Align::Center, int limit = 600) {
  Bounds b = measure(c, font, text);
  char clipped[44];
  if (b.w > limit) {
    b = measure(c, small, text);
    if (b.w > limit) {
      size_t n = strlen(text);
      if (n > sizeof(clipped) - 4) n = sizeof(clipped) - 4;
      memcpy(clipped, text, n);
      do {
        strcpy(clipped + --n, "...");
        b = measure(c, small, clipped);
      } while (n && b.w > limit);
      text = clipped;
    }
  }
  if (align == Align::Center) x -= b.w / 2;
  if (align == Align::Right) x -= b.w;
  c.setCursor(x - b.x, baseline);
  c.setTextColor(color);
  c.print(text);
}

// Fill clockwise from twelve o'clock, one six-degree slice per minute.
inline void minutePie(Adafruit_GFX& c, int minute) {
  constexpr int x = 557, y = 27, radius = 18;
  c.fillCircle(x, y, radius, GxEPD_WHITE);
  c.fillCircle(x, y, radius - 2, GxEPD_BLACK);
  int px = x, py = y - (radius - 1);
  for (int m = 1; m <= minute; ++m) {
    const float angle = m * (6.2831853f / 60);
    const int nx = x + lroundf((radius - 1) * sinf(angle));
    const int ny = y - lroundf((radius - 1) * cosf(angle));
    c.fillTriangle(x, y, px, py, nx, ny, GxEPD_WHITE);
    px = nx;
    py = ny;
  }
}

// A white can on black, or a white cart with a recycling mark on blue.
inline void bin(Adafruit_GFX& c, int x, int y, bool recycle, bool narrow) {
  const int half = narrow ? 6 : 11;
  c.fillRect(x - 4, y - 13, 9, 3, GxEPD_WHITE);
  c.fillRoundRect(x - half - 1, y - 11, 2 * half + 3, 3, 1, GxEPD_WHITE);
  c.fillRoundRect(x - half + 1, y - 6, 2 * half - 1, 18, 2, GxEPD_WHITE);
  if (recycle) {
    for (int i : {-1, 1}) c.fillCircle(x + i * (half - 4), y + 12, 1, GxEPD_WHITE);
    if (narrow) {
      c.fillTriangle(x, y - 4, x - 4, y + 8, x + 4, y + 8, GxEPD_BLUE);
      c.fillTriangle(x, y + 1, x - 2, y + 6, x + 2, y + 6, GxEPD_WHITE);
    } else {
      // Three chasing arrows, sized for the 21-pixel cart.
      static const uint8_t arrows[] PROGMEM = {
        0b00000011, 0b11000000,
        0b00000111, 0b11100000,
        0b00001110, 0b01110010,
        0b00011100, 0b00111110,
        0b00011000, 0b11111110,
        0b00000000, 0b00111110,
        0b01111000, 0b00000000,
        0b00111100, 0b00001110,
        0b01111100, 0b00000111,
        0b01110100, 0b01000111,
        0b11100000, 0b11000111,
        0b11100001, 0b11111110,
        0b01111100, 0b11111100,
        0b00111100, 0b01000000
      };
      c.drawBitmap(x - 8, y - 4, arrows, 16, 14, GxEPD_BLUE);
    }
  } else {
    for (int i : {-1, 0, 1}) c.fillRect(x + i * (half / 2) - 1, y - 3, 2, 12, GxEPD_BLACK);
  }
}

inline void weekRow(Adafruit_GFX& c, const Snapshot& s) {
  for (int i = 0; i < 7; ++i) {
    const int x = 15 + i * 42;
    const char event = s.week[i];
    c.fillRoundRect(x, 8, 38, 38, 6, GxEPD_WHITE);
    if (event == 'T' || event == 'R' || event == 'B') {
      const bool both = event == 'B';
      c.fillRoundRect(x + 2, 10, 34, 34, 4, event == 'T' ? GxEPD_BLACK : GxEPD_BLUE);
      if (both) {
        c.fillRoundRect(x + 2, 10, 17, 34, 4, GxEPD_BLACK);
        c.fillRect(x + 15, 10, 4, 34, GxEPD_BLACK);
        bin(c, x + 10, 27, false, true);
      }
      bin(c, x + (both ? 27 : 19), 27, event != 'T', both);
    } else {
      const char initial[] = {"SMTWTFS"[i], 0};
      label(c, bold, initial, x + 19, 35);
    }
    if (i == s.weekday) c.fillRoundRect(x, 49, 38, 4, 2, GxEPD_YELLOW);
  }
  label(c, small, s.shortDate, 349, 33, GxEPD_WHITE, Align::Center, 72);
}

// Stack two ASCII digits over a short rule. The header and the narrowest
// temperature labels use the built-in 5x7 digits.
inline void fraction(Adafruit_GFX& c, uint8_t quarters, int x, int y,
                     const GFXfont* font, uint16_t ink) {
  const char numerator[] = {quarters == 3 ? '3' : '1', 0};
  const char denominator[] = {quarters == 2 ? '2' : '4', 0};
  if (!font) {
    c.setFont();
    c.drawChar(x - 2, y - 8, numerator[0], ink, ink, 1);
    c.drawFastHLine(x - 3, y, 7, ink);
    c.drawChar(x - 2, y + 2, denominator[0], ink, ink, 1);
    return;
  }
  const Bounds digit = measure(c, *font, "2");
  label(c, *font, numerator, x, y - 4, ink);
  c.fillRect(x - digit.w / 2 - 2, y - 1, digit.w + 4, 2, ink);
  label(c, *font, denominator, x, y + digit.h + 2, ink);
}

inline void header(Adafruit_GFX& c, const Snapshot& s, Screen mode, int16_t localQuarters,
                   float batteryVoltage) {
  const bool waiting = mode == Screen::Waiting;
  const bool stale = mode == Screen::Stale;
  if (mode == Screen::Fresh && s.week[0]) weekRow(c, s);
  else label(c, bold, waiting ? "Waiting for data" : s.date, 15, 36, GxEPD_WHITE, Align::Left, 358);
  const TemperatureLabel value(localQuarters);
  const int digits = measure(c, bold, value.whole).w;
  const int extra = value.fraction ? 10 : 0;
  const int left = 413 - (digits + extra + 9) / 2;
  label(c, bold, value.whole, left, 36, GxEPD_WHITE, Align::Left);
  if (value.fraction) fraction(c, value.fraction, left + digits + 5, 28, nullptr, GxEPD_WHITE);
  const int degree = left + digits + extra + 5;
  c.drawCircle(degree, 22, 3, GxEPD_WHITE);
  c.drawCircle(degree, 22, 2, GxEPD_WHITE);
  char battery[8];
  if (batteryLabel(batteryVoltage, battery)) {
    const uint16_t ink = batteryVoltage <= 3.5f ? GxEPD_RED : GxEPD_WHITE;
    label(c, bold, battery, 517, 36, ink, Align::Right, 75);
  }
  const int minute = snapshotMinute(s, mode);
  if (stale) label(c, small, "STALE", 585, 34, GxEPD_RED, Align::Right);
  else if (minute >= 0) minutePie(c, minute);
}

// Share a column with the degree sign so the fraction never shrinks the
// whole number, even with the garage light on.
inline void temperature(Adafruit_GFX& c, int16_t quarters, int x, int y, int width) {
  if (quarters == kUnknown) {
    label(c, jumbo, "?", x, y + 17);
    return;
  }
  const TemperatureLabel value(quarters);
  if (quarters && quarters > -4 && quarters < 4) {
    const int center = x - 13 + (quarters < 0 ? 14 : 0);
    if (quarters < 0) c.fillRect(center - 39, y - 3, 21, 6, GxEPD_BLACK);
    fraction(c, value.fraction, center, y, &large, GxEPD_BLACK);
    c.fillCircle(center + 26, y - 21, 8, GxEPD_BLACK);
    c.fillCircle(center + 26, y - 21, 5, GxEPD_WHITE);
    return;
  }
  Bounds b = measure(c, jumbo, value.whole, 2);
  const bool compact = b.w + 30 > width;
  if (compact) b = measure(c, large, value.whole, 2);
  const bool smallest = b.w + 22 > width;
  if (smallest) b = measure(c, jumbo, value.whole);
  const int radius = smallest ? 6 : compact ? 8 : 11;
  const int left = x - (b.w + 2 * radius + 6) / 2;
  const int top = y - b.h / 2;
  c.setCursor(left - b.x, top - b.y);
  c.setTextColor(GxEPD_BLACK);
  c.print(value.whole);
  const int dx = left + b.w + radius + 5;
  c.fillCircle(dx, top + radius, radius, GxEPD_BLACK);
  c.fillCircle(dx, top + radius, radius * 2 / 3, GxEPD_WHITE);
  if (value.fraction) {
    fraction(c, value.fraction, dx, y + (compact ? 10 : 13),
             smallest ? nullptr : compact ? &small : &bold, GxEPD_BLACK);
  }
}

inline void lockIcon(Adafruit_GFX& c, int x, int y, bool locked, int scale = 1) {
  const uint16_t ink = locked ? GxEPD_GREEN : GxEPD_RED;
  // Swing the shackle out to the right so the shape alone shows the state.
  const int bodyX = locked ? x : x - 4 * scale;
  const int archX = locked ? bodyX : bodyX + 16 * scale;
  const int archY = y - 7 * scale;
  c.fillCircle(archX, archY, 10 * scale, ink);
  c.fillCircle(archX, archY, 5 * scale, GxEPD_WHITE);
  c.fillRect(archX - 10 * scale, archY, 20 * scale + 1, 11 * scale, GxEPD_WHITE);
  c.fillRect(archX - 10 * scale, archY, 5 * scale, 7 * scale, ink);
  c.fillRect(archX + 5 * scale + 1, archY, 5 * scale, (locked ? 7 : 4) * scale, ink);

  c.fillRoundRect(bodyX - 14 * scale, y - scale, 28 * scale + 1, 19 * scale, 3 * scale, ink);
  c.fillCircle(bodyX, y + 6 * scale, 3 * scale, GxEPD_WHITE);
  c.fillRect(bodyX - scale, y + 6 * scale, 2 * scale + 1, 8 * scale, GxEPD_WHITE);
}

inline void lockState(Adafruit_GFX& c, const char* state, int x, int y) {
  const bool locked = !strcmp(state, "locked");
  if (!*state) {
    label(c, jumbo, "?", x, y + 17);
  } else if (!strcmp(state, "jammed")) {
    c.fillTriangle(x, y - 32, x - 34, y + 27, x + 34, y + 27, GxEPD_RED);
    label(c, large, "!", x, y + 17, GxEPD_WHITE);
  } else if (locked || !strcmp(state, "unlocked") || !strcmp(state, "open")) {
    lockIcon(c, x, y - 1, locked, 2);
  } else {
    // Locking, unlocking or opening. Don't imply a confirmed position.
    for (int i : {-1, 0, 1}) c.fillCircle(x + i * 20, y, 7, GxEPD_ORANGE);
  }
}

inline void lightIcon(Adafruit_GFX& c, const char* state, int x, int y) {
  if (!*state) {
    label(c, jumbo, "?", x, y + 17);
    return;
  }
  const bool on = !strcmp(state, "on");
  const uint16_t fill = on ? GxEPD_YELLOW : GxEPD_WHITE;
  c.fillCircle(x, y - 6, 23, GxEPD_BLACK);
  c.fillRect(x - 12, y + 10, 25, 12, GxEPD_BLACK);
  c.fillCircle(x, y - 6, 19, fill);
  c.fillRect(x - 8, y + 9, 17, 9, fill);
  c.fillRect(x - 11, y + 24, 23, 4, GxEPD_BLACK);
  c.fillRect(x - 7, y + 30, 15, 4, GxEPD_BLACK);
  if (on) {
    for (int s : {-1, 1}) {
      c.fillRect(x + s * 34 - 5, y - 8, 11, 5, GxEPD_ORANGE);
      for (int t : {-1, 1})
        for (int i = -2; i <= 2; ++i)
          c.drawLine(x + s * 22 + i, y - 6 + t * 19, x + s * 30 + i, y - 6 + t * 26, GxEPD_ORANGE);
    }
  }
}

constexpr int columnX[] = {105, 300, 495};

inline void weather(Adafruit_GFX& c, const Snapshot& s, Screen mode) {
  for (int x : columnX) c.fillRoundRect(x - 90, 59, 181, 120, 11, GxEPD_WHITE);
  const Icon icon = iconFor(s.condition);
  weatherIcon(c, icon, columnX[0], 118);
  if (icon == Icon::Unknown || icon == Icon::Alert) {
    label(c, jumbo, icon == Icon::Alert ? "!" : "?", columnX[0], 135);
  }
  temperature(c, s.outdoor, columnX[1], 103, 169);
  label(c, bold, "Chicago", columnX[1], 166);
  const bool lit = mode == Screen::Fresh && s.garageLit;
  temperature(c, s.rooms[2][0], lit ? 476 : columnX[2], 103, lit ? 131 : 169);
  label(c, bold, "Garage", columnX[2], 166);
  if (lit) {
    // Leave the full-sized light icons to the equipment badges.
    const int x = 562, y = 100;
    c.fillCircle(x, y, 11, GxEPD_BLACK);
    c.fillCircle(x, y, 9, GxEPD_YELLOW);
    c.fillRect(x - 5, y + 10, 11, 2, GxEPD_BLACK);
    c.fillRect(x - 4, y + 14, 9, 2, GxEPD_BLACK);
    c.fillRect(x - 2, y + 18, 5, 2, GxEPD_BLACK);
    for (int i : {-1, 1}) {
      c.fillRect(x + i * 16 - 2, y - 1, 5, 2, GxEPD_ORANGE);
      for (int j : {-1, 1})
        c.drawLine(x + i * 10, y + j * 9, x + i * 14, y + j * 13, GxEPD_ORANGE);
    }
  }
}

inline void fridgeIcon(Adafruit_GFX& c, const char* state, int x, int y) {
  if (!*state) {
    label(c, jumbo, "?", x, y + 17);
    return;
  }
  const bool open = !strcmp(state, "open");
  const uint16_t ink = open ? GxEPD_RED : GxEPD_BLACK;
  if (open) x -= 10;
  c.fillRoundRect(x - 23, y - 32, 47, 64, 6, ink);
  c.fillRect(x - 19, y - 28, 39, 16, GxEPD_WHITE);
  c.fillRect(x - 19, y - 8, 39, 36, GxEPD_WHITE);
  c.fillRect(x - 14, y - 24, 4, 9, ink);
  if (open) {
    for (int dy : {3, 15}) c.fillRect(x - 19, y + dy, 39, 3, ink);
    c.fillRect(x + 26, y - 8, 19, 40, ink);
    c.fillRect(x + 38, y - 3, 3, 12, GxEPD_WHITE);
  } else {
    c.fillRect(x - 14, y - 4, 4, 16, ink);
  }
}

// x and y locate the icon. Each block reserves the same baseline below it.
inline void block(Adafruit_GFX& c, int x, int y, const char* name, uint16_t ink = GxEPD_BLACK) {
  c.fillRoundRect(x - 90, y - 41, 181, 109, 11, GxEPD_WHITE);
  label(c, bold, name, x, y + 57, ink, Align::Center, 169);
}

inline void entryRow(Adafruit_GFX& c, const Snapshot& s, int y) {
  static const char* const names[] = {"Front", "Side", "Back"};
  for (int i = 0; i < 3; ++i) {
    // The contact and lock can be unavailable independently.
    char name[20];
    snprintf(name, sizeof(name), "%s%s", names[i], s.doors[i][0] ? "" : " ?");
    const bool open = !strcmp(s.doors[i], "open");
    block(c, columnX[i], y, name, open ? GxEPD_RED : GxEPD_BLACK);
    lockState(c, s.locks[i], columnX[i], y);
  }
}

inline void statusGrid(Adafruit_GFX& c, const Snapshot& s, const char* footer) {
  // Tighten the gaps only when HA supplies a footer message.
  const bool hasFooter = footer[0] != 0;
  entryRow(c, s, hasFooter ? 228 : 236);
  const int y = hasFooter ? 347 : 361;
  block(c, columnX[0], y, "Fridge", !strcmp(s.doors[3], "open") ? GxEPD_RED : GxEPD_BLACK);
  fridgeIcon(c, s.doors[3], columnX[0], y);
  block(c, columnX[1], y, "Plants");
  lightIcon(c, s.lights[0], columnX[1], y);
  block(c, columnX[2], y, "I Love Lamp");
  lightIcon(c, s.lights[1], columnX[2], y);
  if (hasFooter) label(c, bold, footer, 300, 439, GxEPD_WHITE, Align::Center, 570);
}

inline void climatePanel(Adafruit_GFX& c, const FrameClimate& local) {
  c.fillRoundRect(15, 282, 571, 157, 11, GxEPD_WHITE);
  label(c, small, "Frame temperature", 26, 313, GxEPD_BLACK, Align::Left);
  label(c, small, "Humidity", 509, 313);
  char rh[8] = "?";
  if (isfinite(local.humidity)) snprintf(rh, sizeof(rh), "%d%%", int(roundf(local.humidity)));
  label(c, jumbo, rh, 509, 398, GxEPD_BLUE);

  int low = 32767, high = -32767;
  for (int value : local.history) {
    if (value == kUnknown) continue;
    if (value < low) low = value;
    if (value > high) high = value;
  }
  if (low > high) {
    label(c, body, "Thermo unavailable", 217, 388);
    return;
  }
  // Scale to whole degrees with at least a 2 C span. Keep missing slots
  // blank so a disconnected sensor never appears to hold a constant value.
  low = int(floorf(low / 10.0f));
  high = int(ceilf(high / 10.0f));
  if (high - low < 2) { --low; ++high; }
  for (int i = 0; i < 2; ++i) {
    const int y = 344 + i * 54;
    char mark[8];
    snprintf(mark, sizeof(mark), "%d", i ? low : high);
    label(c, small, mark, 68, y + 6, GxEPD_BLACK, Align::Right);
    c.drawFastHLine(83, y, 313, GxEPD_BLACK);
  }
  label(c, small, "-6 h", 83, 429);
  label(c, small, "-3 h", 239, 429);
  label(c, small, "Now", 395, 429);
  int previousY = 0;
  for (int i = 0; i < FrameClimate::slots; ++i) {
    const int value = local.history[i];
    if (value == kUnknown) { previousY = 0; continue; }
    const int x = 83 + 13 * i;
    const int y = 398 - (value - low * 10) * 54 / ((high - low) * 10);
    if (previousY) {
      for (int dy = -1; dy <= 1; ++dy)
        c.drawLine(x - 13, previousY + dy, x, y + dy, GxEPD_BLUE);
    }
    c.fillCircle(x, y, i == FrameClimate::slots - 1 ? 5 : 2, GxEPD_BLUE);
    previousY = y;
  }
}

inline void entryView(Adafruit_GFX& c, const Snapshot& s, Screen mode, const FrameClimate& local) {
  if (mode == Screen::Fresh) {
    int locked = 0;
    for (const auto& state : s.locks) {
      if (strcmp(state, "locked") == 0) ++locked;
    }
    char summary[8];
    snprintf(summary, sizeof(summary), "%d / 3", locked);
    c.fillRoundRect(210, 66, 181, 60, 11, GxEPD_WHITE);
    lockIcon(c, 253, 96, true);
    label(c, large, summary, 325, 109);
    entryRow(c, s, 186);
  } else {
    label(c, large, "Entry states hidden", 300, 162, GxEPD_RED);
    label(c, body, "No fresh Home Assistant sample", 300, 211, GxEPD_WHITE);
  }
  climatePanel(c, local);
}

inline void headline(Adafruit_GFX& c, const char* text, int middle, int scale) {
  const Bounds b = measure(c, jumbo, text, scale);
  c.setCursor(300 - b.w / 2 - b.x, middle - b.h / 2 - b.y);
  c.setTextColor(GxEPD_WHITE);
  c.print(text);
}

// A black gap on each side keeps the red slash distinct on colored e-paper.
inline void strike(Adafruit_GFX& c, int y, int half, int width) {
  for (int w : {width + width / 2, width}) {
    const uint16_t ink = w == width ? GxEPD_RED : GxEPD_BLACK;
    const int left = 300 - half, right = 300 + half;
    const int top = y - half, bottom = y + half;
    c.fillTriangle(left - w, top + w, left + w, top - w, right - w, bottom + w, ink);
    c.fillTriangle(right + w, bottom - w, left + w, top - w, right - w, bottom + w, ink);
  }
}

inline void warning(Adafruit_GFX& c, Outage outage, const StationAddress& station) {
  c.fillScreen(GxEPD_BLACK);
  if (outage == Outage::NoWiFi) {
    // Cut a sector from three concentric rings above the signal dot.
    for (int r : {204, 144, 84}) {
      c.fillCircle(300, 242, r, GxEPD_WHITE);
      c.fillCircle(300, 242, r - 31, GxEPD_BLACK);
    }
    c.fillRect(0, 242, 600, 206, GxEPD_BLACK);
    c.fillTriangle(0, 0, 0, 242, 300, 242, GxEPD_BLACK);
    c.fillTriangle(599, 0, 599, 242, 300, 242, GxEPD_BLACK);
    c.fillCircle(300, 242, 23, GxEPD_WHITE);
    strike(c, 141, 112, 10);
    headline(c, "No WiFi", 360, 3);
    return;
  }

  c.fillTriangle(222, 78, 300, 14, 378, 78, GxEPD_WHITE);
  c.fillRect(244, 78, 113, 54, GxEPD_WHITE);
  c.fillRect(285, 90, 31, 42, GxEPD_BLACK);
  strike(c, 76, 56, 6);
  headline(c, "No Home", 192, 2);
  headline(c, "Assistant", 277, 2);

  char ip[16], mac[18];
  station.format(ip, mac);
  const int ipWidth = measure(c, large, ip).w;
  const int macWidth = measure(c, large, mac).w;
  const int valueX = 300 + (measure(c, bold, "MAC").w + 24 -
                            (ipWidth > macWidth ? ipWidth : macWidth)) / 2;
  c.fillRect(0, 337, 600, 111, GxEPD_WHITE);
  label(c, bold, "IP", valueX - 24, 379, GxEPD_BLACK, Align::Right);
  label(c, bold, "MAC", valueX - 24, 425, GxEPD_BLACK, Align::Right);
  label(c, large, ip, valueX, 379, GxEPD_BLACK, Align::Left);
  label(c, large, mac, valueX, 425, GxEPD_BLACK, Align::Left);
}

}  // namespace dashboard

inline void drawEmptyBattery(Adafruit_GFX& canvas) {
  canvas.fillScreen(GxEPD_BLACK);
  canvas.fillRoundRect(104, 132, 364, 184, 33, GxEPD_WHITE);
  canvas.fillRoundRect(116, 144, 340, 160, 21, GxEPD_BLACK);
  canvas.fillRoundRect(478, 192, 18, 64, 9, GxEPD_WHITE);
  canvas.fillRect(478, 192, 8, 64, GxEPD_WHITE);
  canvas.fillRoundRect(126, 154, 21, 140, 10, GxEPD_RED);
}

// Each page uses the same snapshot. Never read the clock, MQTT or live
// sensors during a frame.
inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode,
                          View view, const FrameClimate& climate, float batteryVoltage = NAN,
                          const char* updateFooter = nullptr) {
  canvas.fillScreen(GxEPD_BLACK);
  dashboard::header(canvas, sample, mode, climate.quarterDegreesC(), batteryVoltage);
  if (!updateFooter && view == View::Entries) {
    dashboard::entryView(canvas, sample, mode, climate);
    return;
  }
  if (updateFooter && mode != Screen::Fresh)
    dashboard::label(canvas, dashboard::bold, updateFooter, 300, 439, GxEPD_WHITE,
                     dashboard::Align::Center, 570);
  if (mode == Screen::Waiting) {
    dashboard::label(canvas, dashboard::large, "WAITING FOR DATA", 300, 222, GxEPD_WHITE);
    dashboard::label(canvas, dashboard::body, "No verified Home Assistant sample", 300, 267, GxEPD_WHITE);
    return;
  }
  dashboard::weather(canvas, sample, mode);
  if (mode == Screen::Fresh) dashboard::statusGrid(canvas, sample, updateFooter ? updateFooter : sample.footer);
  else dashboard::label(canvas, dashboard::large, "Check Home Assistant", 300, 331, GxEPD_RED);
}

inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode) {
  drawDashboard(canvas, sample, mode, View::Dashboard, FrameClimate{});
}

inline void drawFrame(Adafruit_GFX& canvas, const DashboardState& state,
                      const FrameClimate& climate, const char* updateFooter = nullptr) {
  if (state.batteryLow()) drawEmptyBattery(canvas);
  else if (!updateFooter && state.outage() != Outage::None)
    dashboard::warning(canvas, state.outage(), state.station);
  else
    drawDashboard(canvas, state.sample, state.mode, state.view, climate,
                  state.batteryVoltage, updateFooter);
}

#pragma once

#include "Snapshot.h"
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

// Align the visible ink, including negative side bearings. HA's formatted
// dates and times fit at full size. Bound unexpected strings to their cells.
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
  c.fillCircle(x, y, radius, GxEPD_BLACK);
  c.fillCircle(x, y, radius - 2, GxEPD_WHITE);
  int px = x, py = y - (radius - 1);
  for (int m = 1; m <= minute; ++m) {
    const float angle = m * (6.2831853f / 60);
    const int nx = x + lroundf((radius - 1) * sinf(angle));
    const int ny = y - lroundf((radius - 1) * cosf(angle));
    c.fillTriangle(x, y, px, py, nx, ny, GxEPD_BLACK);
    px = nx;
    py = ny;
  }
}

inline void header(Adafruit_GFX& c, const Snapshot& s, Screen mode, int16_t localC,
                   float batteryVoltage) {
  const bool waiting = mode == Screen::Waiting;
  const bool stale = mode == Screen::Stale;
  label(c, bold, waiting ? "Waiting for data" : s.date, 15, 36, GxEPD_BLACK, Align::Left, 316);
  char value[7] = "?";
  if (localC != kUnknown) snprintf(value, sizeof(value), "%d", int(localC));
  const int right = 385 + (int(measure(c, bold, value).w) - 26) / 2;
  label(c, bold, value, right, 36, GxEPD_BLUE, Align::Right);
  c.drawCircle(right + 5, 22, 3, GxEPD_BLUE);
  c.drawCircle(right + 5, 22, 2, GxEPD_BLUE);
  char battery[8];
  if (batteryLabel(batteryVoltage, battery)) {
    const uint16_t ink = batteryVoltage <= 3.5f ? GxEPD_RED : GxEPD_BLACK;
    label(c, bold, battery, 513, 36, ink, Align::Right, 94);
  }
  const int minute = snapshotMinute(s, mode);
  if (stale) label(c, small, "STALE", 585, 34, GxEPD_RED, Align::Right);
  else if (minute >= 0) minutePie(c, minute);
  c.fillRect(15, 54, 570, 3, GxEPD_BLACK);
}

// The bundled ASCII fonts omit the degree sign. Include its width when centering.
inline void temperature(Adafruit_GFX& c, int16_t value, int x, int y) {
  if (value == kUnknown) {
    label(c, jumbo, "?", x, y + 17);
    return;
  }
  char text[7];
  snprintf(text, sizeof(text), "%d", int(value));
  Bounds b = measure(c, jumbo, text, 2);
  const bool compact = b.w + 30 > 180;
  if (compact) b = measure(c, large, text, 2);
  const int radius = compact ? 8 : 11;
  const int left = x - (b.w + 2 * radius + 6) / 2;
  const int top = y - b.h / 2;
  c.setCursor(left - b.x, top - b.y);
  c.setTextColor(GxEPD_BLACK);
  c.print(text);
  const int dx = left + b.w + radius + 5;
  c.fillCircle(dx, top + radius, radius, GxEPD_BLACK);
  c.fillCircle(dx, top + radius, radius * 2 / 3, GxEPD_WHITE);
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

inline void weather(Adafruit_GFX& c, const Snapshot& s, Screen mode) {
  const Icon icon = iconFor(s.condition);
  weatherIcon(c, icon);
  if (icon == Icon::Unknown || icon == Icon::Alert) {
    label(c, jumbo, icon == Icon::Alert ? "!" : "?", 73, 151);
  }
  constexpr int centerY = 132;
  temperature(c, snapshotCelsius(s.outdoor), 229, centerY);
  c.fillRect(325, 80, 2, 104, GxEPD_BLACK);
  const bool lit = mode == Screen::Fresh && s.garageLit;
  temperature(c, snapshotCelsius(s.rooms[2][0]), lit ? 417 : 456, centerY);
  if (lit) lightIcon(c, "on", 546, centerY);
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
  c.drawRoundRect(x - 90, y - 41, 181, 109, 10, GxEPD_BLACK);
  label(c, bold, name, x, y + 57, ink, Align::Center, 169);
}

constexpr int columnX[] = {105, 300, 495};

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

inline void statusGrid(Adafruit_GFX& c, const Snapshot& s) {
  // Tighten the gaps only on pickup days. The last tile ends at y=419
  // with the reminder, leaving room for the 12 pt font's descenders.
  const bool reminder = s.pickup[0] != 0;
  entryRow(c, s, reminder ? 239 : 246);
  const int y = reminder ? 352 : 366;
  block(c, columnX[0], y, "Fridge", !strcmp(s.doors[3], "open") ? GxEPD_RED : GxEPD_BLACK);
  fridgeIcon(c, s.doors[3], columnX[0], y);
  block(c, columnX[1], y, "Plants");
  lightIcon(c, s.lights[0], columnX[1], y);
  block(c, columnX[2], y, "I Love Lamp");
  lightIcon(c, s.lights[1], columnX[2], y);
  if (reminder) label(c, bold, s.pickup, 300, 440, GxEPD_BLUE, Align::Center, 570);
}

inline void climatePanel(Adafruit_GFX& c, const FrameClimate& local) {
  c.drawFastHLine(15, 289, 570, GxEPD_BLACK);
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
    lockIcon(c, 253, 96, true);
    label(c, large, summary, 325, 109);
    entryRow(c, s, 186);
  } else {
    label(c, large, "Entry states hidden", 300, 162, GxEPD_RED);
    label(c, body, "No fresh Home Assistant sample", 300, 211);
  }
  climatePanel(c, local);
}

}  // namespace dashboard

// The caller clears each page to white and disables wrapping. The renderer
// never reads the clock, MQTT or live sensors during a frame.
inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode,
                          View view, const FrameClimate& climate, float batteryVoltage = NAN) {
  dashboard::header(canvas, sample, mode, climate.degreesC(), batteryVoltage);
  if (view == View::Entries) {
    dashboard::entryView(canvas, sample, mode, climate);
    return;
  }
  if (mode == Screen::Waiting) {
    dashboard::label(canvas, dashboard::large, "WAITING FOR DATA", 300, 222);
    dashboard::label(canvas, dashboard::body, "No verified Home Assistant sample", 300, 267);
    return;
  }
  dashboard::weather(canvas, sample, mode);
  if (mode == Screen::Fresh) dashboard::statusGrid(canvas, sample);
  else dashboard::label(canvas, dashboard::large, "Check Home Assistant", 300, 331, GxEPD_RED);
}

inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode) {
  drawDashboard(canvas, sample, mode, View::Dashboard, FrameClimate{});
}

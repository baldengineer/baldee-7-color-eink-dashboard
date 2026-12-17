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

inline void header(Adafruit_GFX& c, const Snapshot& s, Screen mode, int16_t localF,
                   float batteryVoltage) {
  const bool waiting = mode == Screen::Waiting;
  const bool stale = mode == Screen::Stale;
  label(c, bold, waiting ? "Waiting for data" : s.date, 15, 36, GxEPD_BLACK, Align::Left, 316);
  char value[7] = "?";
  if (localF != kUnknown) snprintf(value, sizeof(value), "%d", int(localF));
  const int right = 374 + (int(measure(c, bold, value).w) - 26) / 2;
  label(c, bold, value, right, 36, GxEPD_BLUE, Align::Right);
  c.drawCircle(right + 5, 22, 3, GxEPD_BLUE);
  c.drawCircle(right + 5, 22, 2, GxEPD_BLUE);
  label(c, bold, "F", right + 11, 36, GxEPD_BLUE, Align::Left);
  char battery[8];
  if (batteryLabel(batteryVoltage, battery))
    label(c, bold, battery, 513, 36, GxEPD_BLACK, Align::Right, 94);
  const int minute = snapshotMinute(s, mode);
  if (stale) label(c, small, "STALE", 585, 34, GxEPD_RED, Align::Right);
  else if (minute >= 0) minutePie(c, minute);
  c.fillRect(15, 54, 570, 3, GxEPD_BLACK);
}

// The bundled ASCII fonts omit the degree sign. Reserve space for the
// circle and the F before centering the current reading in the weather band.
inline void temperature(Adafruit_GFX& c, int16_t value, int center, int baseline,
                        int width, bool outdoor = false) {
  if (value == kUnknown) {
    label(c, outdoor ? jumbo : bold, "?", center, baseline);
    return;
  }
  char text[7];
  snprintf(text, sizeof(text), "%d", int(value));
  Bounds b = measure(c, outdoor ? jumbo : bold, text, outdoor ? 2 : 1);
  int radius = outdoor ? 12 : 4;
  int space = outdoor ? 54 : 11;
  if (b.w + space > width) {
    b = measure(c, outdoor ? large : small, text, outdoor ? 2 : 1);
    radius = outdoor ? 8 : 3;
    space = outdoor ? 38 : 9;
  }
  const int x = center - (b.w + space) / 2;
  if (outdoor) baseline = 120 - b.y - b.h / 2;
  c.setCursor(x - b.x, baseline);
  c.setTextColor(GxEPD_BLACK);
  c.print(text);
  const int dx = x + b.w + radius + (outdoor ? 5 : 2);
  const int dy = baseline + b.y + radius;
  c.fillCircle(dx, dy, radius, GxEPD_BLACK);
  c.fillCircle(dx, dy, radius * 2 / 3, GxEPD_WHITE);
  if (outdoor) {
    const bool compact = radius == 8;
    label(c, compact ? bold : large, "F", dx + radius + 5, baseline + b.y + (compact ? 17 : 25),
          GxEPD_BLACK, Align::Left);
  }
}

inline void forecastDay(Adafruit_GFX& c, const char* day, const int16_t* readings, int y) {
  label(c, body, day, 343, y, GxEPD_BLACK, Align::Left);
  for (int i = 0; i < 2; ++i) {
    const int x = 460 + i * 68;
    const int tip = i ? y : y - 16;
    const int arm = tip + (i ? -6 : 6);
    const uint16_t ink = i ? GxEPD_BLUE : GxEPD_RED;
    c.fillRect(x - 1, y - 16, 3, 17, ink);
    for (int j = -1; j <= 1; ++j) {
      c.drawLine(x + j, tip, x - 6 + j, arm, ink);
      c.drawLine(x + j, tip, x + 6 + j, arm, ink);
    }
    temperature(c, readings[i], x + 34, y, 48);
  }
}

inline void weather(Adafruit_GFX& c, const Snapshot& s) {
  const Condition cond = conditionFor(s.condition);
  weatherIcon(c, cond.icon);
  if (cond.icon == Icon::Unknown || cond.icon == Icon::Alert) {
    label(c, jumbo, cond.icon == Icon::Alert ? "!" : "?", 73, 151);
  }
  temperature(c, s.outdoor, 229, 136, 180, true);
  label(c, bold, cond.label, 229, 189, GxEPD_BLACK, Align::Center, 180);
  c.fillRect(325, 80, 2, 111, GxEPD_BLACK);
  c.drawFastHLine(343, 135, 242, GxEPD_BLACK);
  forecastDay(c, "Today", s.forecast[0], 112);
  forecastDay(c, "Tomorrow", s.forecast[1], 174);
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

inline void entryState(Adafruit_GFX& c, const char* state, int x, int y, bool lock,
                       int scale = 1) {
  if (!*state) {
    label(c, bold, "?", x, y);
    return;
  }
  if (lock) {
    const bool locked = strcmp(state, "locked") == 0;
    if (locked || strcmp(state, "unlocked") == 0) {
      lockIcon(c, x, y - 9, locked, scale);
      return;
    }
  }
  char text[10];
  strcpy(text, state);  // validated HA door or lock state
  text[0] = toupper(text[0]);
  label(c, body, text, x, y, strcmp(state, "closed") == 0 ? GxEPD_BLACK : GxEPD_RED);
}

static const char* const entries[] = {"Front", "Side", "Back"};

inline void tables(Adafruit_GFX& c, const Snapshot& s, bool stale) {
  c.fillRect(15, 215, 267, 40, GxEPD_BLACK);
  label(c, small, "ROOM", 25, 241, GxEPD_WHITE, Align::Left);
  label(c, small, "TEMP  F", 172, 241, GxEPD_WHITE);
  c.drawCircle(192, 231, 3, GxEPD_WHITE);
  label(c, small, "RH", 244, 241, GxEPD_WHITE);
  c.fillRect(296, 215, 289, 40, stale ? GxEPD_RED : GxEPD_BLACK);
  if (stale) {
    label(c, bold, "STALE", 440, 243, GxEPD_WHITE);
    label(c, body, "Entry states hidden", 440, 327);
    label(c, body, "Check Home Assistant", 440, 368);
    c.drawFastHLine(296, 431, 289, GxEPD_BLACK);
  } else {
    label(c, small, "ENTRY", 306, 241, GxEPD_WHITE, Align::Left);
    label(c, small, "DOOR", 423, 241, GxEPD_WHITE);
    label(c, small, "LOCK", 529, 241, GxEPD_WHITE);
  }

  static const char* const rooms[] = {"Kitchen", "Lab", "Garage"};
  for (int i = 0; i < 3; ++i) {
    const int y = 293 + 59 * i;
    c.drawFastHLine(15, y + 20, 267, GxEPD_BLACK);
    label(c, body, rooms[i], 25, y, GxEPD_BLACK, Align::Left);
    temperature(c, s.rooms[i][0], 172, y, 69);
    char rh[8] = "?";
    if (s.rooms[i][1] != kUnknown) snprintf(rh, sizeof(rh), "%d%%", int(s.rooms[i][1]));
    label(c, body, rh, 244, y, GxEPD_BLUE);
    if (stale) continue;
    c.drawFastHLine(296, y + 20, 289, GxEPD_BLACK);
    label(c, body, entries[i], 306, y, GxEPD_BLACK, Align::Left);
    if (i < 2) entryState(c, s.doors[i], 423, y, false);
    else c.fillRect(413, y - 8, 21, 2, GxEPD_BLACK);  // no back contact
    entryState(c, s.locks[i], 529, y, true);
  }
}

inline void climatePanel(Adafruit_GFX& c, const FrameClimate& local) {
  c.fillRect(15, 290, 405, 34, GxEPD_BLACK);
  c.fillRect(432, 290, 153, 34, GxEPD_BLACK);
  label(c, small, "FRAME TEMPERATURE", 26, 313, GxEPD_WHITE, Align::Left);
  label(c, small, "6 HOURS", 408, 313, GxEPD_WHITE, Align::Right);
  label(c, small, "HUMIDITY", 509, 313, GxEPD_WHITE);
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
  // Scale to whole degrees with at least a 2 F span. Keep missing slots
  // blank so a disconnected sensor never appears to hold a constant value.
  low = int(floorf(low / 10.0f));
  high = int(ceilf(high / 10.0f));
  if (high - low < 2) { --low; ++high; }
  for (int i = 0; i < 2; ++i) {
    const int y = 344 + i * 54;
    char mark[8];
    snprintf(mark, sizeof(mark), "%d F", i ? low : high);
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
    char summary[20];
    snprintf(summary, sizeof(summary), "%d OF 3 LOCKED", locked);
    c.fillRect(15, 72, 570, 36, GxEPD_BLACK);
    label(c, small, "ENTRY CHECK", 26, 96, GxEPD_WHITE, Align::Left);
    label(c, small, summary, 574, 96, GxEPD_WHITE, Align::Right);
    for (int i = 0; i < 3; ++i) {
      const int x = 110 + 190 * i;
      if (i) c.drawFastVLine(x - 95, 120, 153, GxEPD_BLACK);
      label(c, bold, entries[i], x, 142);
      entryState(c, s.locks[i], x, 207, true, 2);
      if (i == 2) label(c, body, "No contact", x, 269);
      else if (!s.doors[i][0]) label(c, body, "Door ?", x, 269);
      else if (strcmp(s.doors[i], "closed") == 0) label(c, body, "Door closed", x, 269);
      else label(c, bold, "Door open", x, 269, GxEPD_RED);
    }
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
  dashboard::header(canvas, sample, mode, climate.degreesF(), batteryVoltage);
  if (view == View::Entries) {
    dashboard::entryView(canvas, sample, mode, climate);
    return;
  }
  if (mode == Screen::Waiting) {
    dashboard::label(canvas, dashboard::large, "WAITING FOR DATA", 300, 222);
    dashboard::label(canvas, dashboard::body, "No verified Home Assistant sample", 300, 267);
    return;
  }
  const bool stale = mode == Screen::Stale;
  dashboard::weather(canvas, sample);
  dashboard::tables(canvas, sample, stale);
}

inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode) {
  drawDashboard(canvas, sample, mode, View::Dashboard, FrameClimate{});
}

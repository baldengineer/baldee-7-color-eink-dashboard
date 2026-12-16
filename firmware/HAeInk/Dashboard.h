#pragma once

#include "Snapshot.h"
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

inline void clockFace(Adafruit_GFX& c, int x, int y) {
  c.fillCircle(x, y, 12, GxEPD_BLACK);
  c.fillCircle(x, y, 10, GxEPD_WHITE);
  c.fillRect(x - 1, y - 7, 2, 8, GxEPD_BLACK);
  c.drawLine(x, y, x + 6, y + 3, GxEPD_BLACK);
  c.drawLine(x, y + 1, x + 6, y + 4, GxEPD_BLACK);
}

inline void header(Adafruit_GFX& c, const Snapshot& s, bool stale) {
  label(c, bold, s.date, 15, 36, GxEPD_BLACK, Align::Left, 355);
  clockFace(c, 393, 28);
  label(c, small, stale ? "STALE" : "AS OF", 444, 34, stale ? GxEPD_RED : GxEPD_BLACK);
  label(c, bold, s.time, 585, 36, GxEPD_BLACK, Align::Right, 105);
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

inline void lockIcon(Adafruit_GFX& c, int x, int y, bool locked) {
  const uint16_t ink = locked ? GxEPD_GREEN : GxEPD_RED;
  // Swing the shackle out to the right so the shape alone shows the state.
  const int bodyX = locked ? x : x - 4;
  const int archX = locked ? bodyX : bodyX + 16;
  c.fillCircle(archX, y - 7, 10, ink);
  c.fillCircle(archX, y - 7, 5, GxEPD_WHITE);
  c.fillRect(archX - 10, y - 7, 21, 11, GxEPD_WHITE);
  c.fillRect(archX - 10, y - 7, 5, 7, ink);
  c.fillRect(archX + 6, y - 7, 5, locked ? 7 : 4, ink);

  c.fillRoundRect(bodyX - 14, y - 1, 29, 19, 3, ink);
  c.fillCircle(bodyX, y + 6, 3, GxEPD_WHITE);
  c.fillRect(bodyX - 1, y + 6, 3, 8, GxEPD_WHITE);
}

inline void entryState(Adafruit_GFX& c, const char* state, int x, int y, bool lock) {
  if (!*state) {
    label(c, bold, "?", x, y);
    return;
  }
  if (lock) {
    const bool locked = strcmp(state, "locked") == 0;
    if (locked || strcmp(state, "unlocked") == 0) {
      lockIcon(c, x, y - 9, locked);
      return;
    }
  }
  char text[10];
  strcpy(text, state);  // validated HA door or lock state
  text[0] = toupper(text[0]);
  label(c, body, text, x, y, strcmp(state, "closed") == 0 ? GxEPD_BLACK : GxEPD_RED);
}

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
  static const char* const entries[] = {"Front", "Side", "Back"};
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

}  // namespace dashboard

// The caller clears each page to white and disables wrapping. The renderer
// never reads the clock, MQTT or live sensors during a frame.
inline void drawDashboard(Adafruit_GFX& canvas, const Snapshot& sample, Screen mode) {
  if (mode == Screen::Waiting) {
    dashboard::clockFace(canvas, 300, 162);
    dashboard::label(canvas, dashboard::large, "WAITING FOR DATA", 300, 222);
    dashboard::label(canvas, dashboard::body, "No verified Home Assistant sample", 300, 267);
    return;
  }
  const bool stale = mode == Screen::Stale;
  dashboard::header(canvas, sample, stale);
  dashboard::weather(canvas, sample);
  dashboard::tables(canvas, sample, stale);
}

#pragma once

#include "HeaderValues.h"
#include <Adafruit_GFX.h>
#include <GxEPD2.h>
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

constexpr int columnX[] = {105, 300, 495};

// x and y locate the icon. Each block reserves the same baseline below it.
inline void block(Adafruit_GFX& c, int x, int y, const char* name, uint16_t ink = GxEPD_BLACK) {
  c.fillRoundRect(x - 90, y - 41, 181, 109, 11, GxEPD_WHITE);
  label(c, bold, name, x, y + 57, ink, Align::Center, 169);
}

}  // namespace dashboard

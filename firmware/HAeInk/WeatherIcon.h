#pragma once

#include <Adafruit_GFX.h>
#include <GxEPD2.h>
#include <initializer_list>

namespace dashboard {

// The illustration fits within 61 px horizontally and 58 px vertically. Compose it
// from solid shapes so that it needs no bitmap buffer between page passes.
enum class Icon {
  Sun, Moon, Partly, Cloud, Fog, Rain, Downpour, Hail, Snow, Sleet,
  Lightning, Storm, Wind, WindCloud, Alert, Unknown
};

inline Icon iconFor(const char* code) {
  static const struct { const char* code; Icon icon; } conditions[] = {
    {"sunny", Icon::Sun},
    {"clear-night", Icon::Moon},
    {"partlycloudy", Icon::Partly},
    {"cloudy", Icon::Cloud},
    {"fog", Icon::Fog},
    {"rainy", Icon::Rain},
    {"pouring", Icon::Downpour},
    {"hail", Icon::Hail},
    {"snowy", Icon::Snow},
    {"snowy-rainy", Icon::Sleet},
    {"lightning", Icon::Lightning},
    {"lightning-rainy", Icon::Storm},
    {"windy", Icon::Wind},
    {"windy-variant", Icon::WindCloud},
    {"exceptional", Icon::Alert}
  };
  for (const auto& item : conditions) {
    if (strcmp(item.code, code) == 0) return item.icon;
  }
  return Icon::Unknown;
}

inline void sun(Adafruit_GFX& c, int x, int y) {
  c.fillCircle(x, y, 27, GxEPD_BLACK);
  c.fillCircle(x, y, 23, GxEPD_YELLOW);
  for (int s : {-1, 1}) {
    c.fillRect(x - 2, y + s * 38 - 5, 5, 11, GxEPD_ORANGE);
    c.fillRect(x + s * 38 - 5, y - 2, 11, 5, GxEPD_ORANGE);
    for (int t : {-1, 1}) {
      for (int i = -2; i <= 2; ++i) {
        c.drawLine(x + s * 16 + i, y + t * 28, x + s * 21 + i, y + t * 36, GxEPD_ORANGE);
        c.drawLine(x + s * 28, y + t * 16 + i, x + s * 36, y + t * 21 + i, GxEPD_ORANGE);
      }
    }
  }
}

inline void cloud(Adafruit_GFX& c, int x, int y) {
  // Draw the whole silhouette twice to leave a continuous black contour.
  for (int inset : {0, 4}) {
    const uint16_t ink = inset ? GxEPD_WHITE : GxEPD_BLACK;
    c.fillCircle(x, y - 17, 28 - inset, ink);
    c.fillCircle(x - 27, y, 21 - inset, ink);
    c.fillCircle(x + 27, y, 21 - inset, ink);
    c.fillRect(x - 27, y - 10, 55, 32 - inset, ink);
  }
}

inline void wind(Adafruit_GFX& c, int center, int y, int spacing = 22) {
  for (int i = 0; i < 3; ++i) {
    const int x = center + (i == 1 ? 44 : 23);
    const int left = center - (i == 1 ? 51 : 34);
    const int line = y + spacing * i;
    c.fillCircle(x, line - 8, 10, GxEPD_BLUE);
    c.fillCircle(x, line - 8, 6, GxEPD_WHITE);
    c.fillRect(x - 11, line - 8, 11, 11, GxEPD_WHITE);
    c.fillRect(left, line - 2, x - left, 5, GxEPD_BLUE);
  }
}

inline void weatherIcon(Adafruit_GFX& c, Icon icon, int cx, int cy) {
  switch (icon) {
    case Icon::Sun:
      sun(c, cx, cy);
      return;
    case Icon::Moon:
      c.fillCircle(cx - 2, cy, 43, GxEPD_BLUE);
      c.fillCircle(cx + 17, cy - 15, 37, GxEPD_WHITE);
      for (int i = 0; i < 3; ++i) {
        const int x = cx + (i == 1 ? 13 : 35);
        const int y = cy - 42 + i * 21;
        c.fillRect(x - 2, y - 8, 5, 17, GxEPD_ORANGE);
        c.fillRect(x - 7, y - 2, 15, 5, GxEPD_ORANGE);
      }
      return;
    case Icon::Wind:
      wind(c, cx, cy - 14);
      return;
    case Icon::Partly:
    case Icon::Cloud: {
      const bool partly = icon == Icon::Partly;
      if (partly) sun(c, cx - 11, cy - 11);
      const int x = partly ? cx + 12 : cx;
      const int y = cy + (partly ? 27 : 12);
      cloud(c, x, y);
      c.fillRect(x - 25, y + 9, 51, 3, GxEPD_BLUE);
      return;
    }
    case Icon::Alert:
    case Icon::Unknown:
      c.fillCircle(cx, cy, 39, icon == Icon::Alert ? GxEPD_RED : GxEPD_BLACK);
      c.fillCircle(cx, cy, 35, GxEPD_WHITE);
      return;  // Punctuation is drawn by the caller.
    default:
      break;
  }

  cloud(c, cx, cy - 11);
  if (icon == Icon::WindCloud) {
    wind(c, cx, cy + 17, 20);
  } else if (icon == Icon::Fog) {
    for (int i = 0; i < 3; ++i)
      c.fillRect(cx - (i == 1 ? 51 : 35), cy + 20 + i * 13, 84, 5, GxEPD_BLUE);
  } else {
    const bool bolt = icon == Icon::Lightning || icon == Icon::Storm;
    if (bolt) {
      c.fillTriangle(cx - 4, cy - 3, cx + 17, cy - 3, cx - 17, cy + 30, GxEPD_ORANGE);
      c.fillTriangle(cx + 17, cy - 3, cx - 5, cy + 30, cx - 17, cy + 30, GxEPD_ORANGE);
      c.fillTriangle(cx - 5, cy + 20, cx + 16, cy + 20, cx - 14, cy + 58, GxEPD_ORANGE);
    }
    if (icon == Icon::Lightning) return;
    for (int i = -1; i <= 1; ++i) {
      const int x = cx + i * 30;
      if (bolt && i == 0) continue;
      if (icon == Icon::Snow || (icon == Icon::Sleet && i == 0)) {
        c.fillRect(x - 1, cy + 21, 3, 24, GxEPD_BLUE);
        for (int s : {-1, 1}) {
          for (int j = -1; j <= 1; ++j) {
            c.drawLine(x - 10, cy + 33 + s * 6 + j, x + 10, cy + 33 - s * 6 + j, GxEPD_BLUE);
          }
        }
      } else if (icon == Icon::Hail) {
        c.fillCircle(x, cy + 26, 6, GxEPD_BLUE);
        c.fillCircle(x - 7, cy + 46, 6, GxEPD_BLUE);
      } else {
        const int end = cy + (icon == Icon::Downpour ? 56 : 42);
        for (int j = -2; j <= 2; ++j)
          c.drawLine(x + j + 5, cy + 20, x + j - 5, end, GxEPD_BLUE);
      }
    }
  }
}

}  // namespace dashboard

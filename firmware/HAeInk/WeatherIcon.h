#pragma once

#include <Adafruit_GFX.h>
#include <GxEPD2.h>
#include <initializer_list>

namespace dashboard {

// The weather illustration occupies x=15..133, y=76..193. Compose it
// from solid shapes so that it needs no bitmap buffer between page passes.
enum class Icon {
  Sun, Moon, Partly, Cloud, Fog, Rain, Downpour, Hail, Snow, Sleet,
  Lightning, Storm, Wind, WindCloud, Alert, Unknown
};

struct Condition {
  const char* code;
  const char* label;
  Icon icon;
};

inline Condition conditionFor(const char* code) {
  static const Condition conditions[] = {
    {"sunny", "Sunny", Icon::Sun},
    {"clear-night", "Clear night", Icon::Moon},
    {"partlycloudy", "Partly cloudy", Icon::Partly},
    {"cloudy", "Cloudy", Icon::Cloud},
    {"fog", "Fog", Icon::Fog},
    {"rainy", "Rainy", Icon::Rain},
    {"pouring", "Heavy rain", Icon::Downpour},
    {"hail", "Hail", Icon::Hail},
    {"snowy", "Snowy", Icon::Snow},
    {"snowy-rainy", "Snow and rain", Icon::Sleet},
    {"lightning", "Lightning", Icon::Lightning},
    {"lightning-rainy", "Thunderstorms", Icon::Storm},
    {"windy", "Windy", Icon::Wind},
    {"windy-variant", "Windy, cloudy", Icon::WindCloud},
    {"exceptional", "Exceptional", Icon::Alert}
  };
  for (const auto& item : conditions) {
    if (strcmp(item.code, code) == 0) return item;
  }
  return {code, *code ? code : "?", Icon::Unknown};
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

inline void wind(Adafruit_GFX& c, int y, int spacing = 22) {
  for (int i = 0; i < 3; ++i) {
    const int x = i == 1 ? 117 : 96;
    const int left = i == 1 ? 22 : 39;
    const int line = y + spacing * i;
    c.fillCircle(x, line - 8, 10, GxEPD_BLUE);
    c.fillCircle(x, line - 8, 6, GxEPD_WHITE);
    c.fillRect(x - 11, line - 8, 11, 11, GxEPD_WHITE);
    c.fillRect(left, line - 2, x - left, 5, GxEPD_BLUE);
  }
}

inline void weatherIcon(Adafruit_GFX& c, Icon icon) {
  switch (icon) {
    case Icon::Sun:
      sun(c, 73, 134);
      return;
    case Icon::Moon:
      c.fillCircle(71, 134, 43, GxEPD_BLUE);
      c.fillCircle(90, 119, 37, GxEPD_WHITE);
      for (int i = 0; i < 3; ++i) {
        const int x = i == 1 ? 86 : 108;
        const int y = 92 + i * 21;
        c.fillRect(x - 2, y - 8, 5, 17, GxEPD_ORANGE);
        c.fillRect(x - 7, y - 2, 15, 5, GxEPD_ORANGE);
      }
      return;
    case Icon::Wind:
      wind(c, 120);
      return;
    case Icon::Partly:
    case Icon::Cloud: {
      const bool partly = icon == Icon::Partly;
      if (partly) sun(c, 62, 123);
      const int x = partly ? 85 : 73;
      const int y = partly ? 161 : 146;
      cloud(c, x, y);
      c.fillRect(x - 25, y + 9, 51, 3, GxEPD_BLUE);
      return;
    }
    case Icon::Alert:
    case Icon::Unknown:
      c.fillCircle(73, 134, 39, icon == Icon::Alert ? GxEPD_RED : GxEPD_BLACK);
      c.fillCircle(73, 134, 35, GxEPD_WHITE);
      return;  // Punctuation is drawn by the caller.
    default:
      break;
  }

  cloud(c, 73, 123);
  if (icon == Icon::WindCloud) {
    wind(c, 151, 20);
  } else if (icon == Icon::Fog) {
    for (int i = 0; i < 3; ++i) c.fillRect(i == 1 ? 22 : 38, 154 + i * 13, 84, 5, GxEPD_BLUE);
  } else {
    const bool bolt = icon == Icon::Lightning || icon == Icon::Storm;
    if (bolt) {
      c.fillTriangle(69, 131, 90, 131, 56, 164, GxEPD_ORANGE);
      c.fillTriangle(90, 131, 68, 164, 56, 164, GxEPD_ORANGE);
      c.fillTriangle(68, 154, 89, 154, 59, 192, GxEPD_ORANGE);
    }
    if (icon == Icon::Lightning) return;
    for (int i = -1; i <= 1; ++i) {
      const int x = 73 + i * 30;
      if (bolt && i == 0) continue;
      if (icon == Icon::Snow || (icon == Icon::Sleet && i == 0)) {
        c.fillRect(x - 1, 155, 3, 24, GxEPD_BLUE);
        for (int s : {-1, 1}) {
          for (int j = -1; j <= 1; ++j) {
            c.drawLine(x - 10, 167 + s * 6 + j, x + 10, 167 - s * 6 + j, GxEPD_BLUE);
          }
        }
      } else if (icon == Icon::Hail) {
        c.fillCircle(x, 160, 6, GxEPD_BLUE);
        c.fillCircle(x - 7, 180, 6, GxEPD_BLUE);
      } else {
        const int end = icon == Icon::Downpour ? 190 : 176;
        for (int j = -2; j <= 2; ++j) c.drawLine(x + j + 5, 154, x + j - 5, end, GxEPD_BLUE);
      }
    }
  }
}

}  // namespace dashboard

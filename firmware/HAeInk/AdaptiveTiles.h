#pragma once

#include "DashboardGraphics.h"
#include "DashboardState.h"

namespace dashboard {

// Fit the whole number, optional stacked fraction, and degree mark as one
// unit. Measure the pair before drawing so both forecasts use the same type.
struct TileTemperature {
  TemperatureLabel value;
  bool known;

  explicit TileTemperature(int16_t q) : value(q), known(q != kUnknown) {}

  int width(Adafruit_GFX& c, const GFXfont& font) const {
    return measure(c, font, value.whole).w + (value.fraction ? 11 : 0) + (known ? 10 : 0);
  }

  void draw(Adafruit_GFX& c, const GFXfont& font, int left, int y) const {
    const int half = measure(c, font, "0").h / 2;
    label(c, font, value.whole, left, y + half, GxEPD_BLACK, Align::Left);
    const int degree = left + width(c, font) - 4;
    if (value.fraction) fraction(c, value.fraction, degree - 11, y, nullptr, GxEPD_BLACK);
    if (known) {
      c.fillCircle(degree, y - half + 3, 4, GxEPD_BLACK);
      c.fillCircle(degree, y - half + 3, 2, GxEPD_WHITE);
    }
  }
};

inline void forecastTile(Adafruit_GFX& c, int x, int y, const int16_t (&pair)[2], bool tomorrow) {
  block(c, x, y, tomorrow ? "Tomorrow" : "Today");
  const TileTemperature values[] = {TileTemperature(pair[0]), TileTemperature(pair[1])};
  for (auto font : {&large, &bold, &small}) {
    const int total = values[0].width(c, *font) + values[1].width(c, *font) + 44;
    if (total > 170 && font != &small) continue;
    int left = x - total / 2;
    for (int i = 0; i < 2; ++i) {
      const int dy = i ? 1 : -1;
      const uint16_t ink = i ? GxEPD_BLUE : GxEPD_RED;
      c.fillRect(left + 5, y - 9, 4, 19, ink);
      c.fillTriangle(left, y + dy * 3, left + 14, y + dy * 3, left + 7, y + dy * 13, ink);
      values[i].draw(c, *font, left + 17, y);
      left += values[i].width(c, *font) + 27;
    }
    break;
  }
}

constexpr int dropRadius = 18;

inline void humidityDrop(Adafruit_GFX& c, int x, int y, int16_t percent) {
  const int quarters = humidityQuarters(percent);
  if (quarters < 0) {
    label(c, bold, "?", x, y + 9, GxEPD_BLUE);
    return;
  }

  c.fillTriangle(x, y - 24, x - 15, y - 4, x + 15, y - 4, GxEPD_BLUE);
  c.fillCircle(x, y + 6, dropRadius, GxEPD_BLUE);
  // Clear the space above the waterline, leaving a blue rim. Each group
  // gives the inside half-widths for one quarter of the drop, top down.
  static constexpr uint8_t inside[] = {
     0,  1,  2,  2,  3,  4,  5,  5,  6,  7,
     8,  8,  9, 10, 11, 11, 12, 13, 13, 14,
    14, 14, 15, 15, 15, 15, 15, 15, 15, 14,
    14, 14, 13, 13, 12, 11, 10,  9,  7,  5
  };
  const int emptyRows = (4 - quarters) * (sizeof(inside) / 4);
  for (int row = 0; row < emptyRows; ++row) {
    const int half = inside[row];
    c.drawFastHLine(x - half, y - 19 + row, 2 * half + 1, GxEPD_WHITE);
  }
}

inline void roomTile(Adafruit_GFX& c, int x, int y, const int16_t (&room)[2], const char* name) {
  block(c, x, y, name);
  const TileTemperature temp(room[0]);
  for (auto font : {&jumbo, &large, &bold, &small}) {
    const int dropCenter = temp.width(c, *font) + 11 + dropRadius;
    const int total = dropCenter + dropRadius + 1;
    if (total > 169) continue;
    const int left = x - total / 2;
    temp.draw(c, *font, left, y);
    humidityDrop(c, left + dropCenter, y, room[1]);
    break;
  }
}

inline void plotGarage(Adafruit_GFX& c, int x, int y, const TileSettings& ui,
                       const GarageHistory* history) {
  char caption[20];
  snprintf(caption, sizeof(caption), "Garage %d h", ui.hours);
  block(c, x, y, caption);
  const int count = ui.hours * 4;
  const int first = GarageHistory::slots - 1 - count;
  int16_t values[GarageHistory::slots];
  int low = 32767, high = -32767;
  for (int i = 0; i <= count; ++i) {
    const int16_t f = history ? history->centiF[first + i] : kUnknown;
    values[i] = f == kUnknown ? kUnknown : ui.quarters(f * 10L);
    if (values[i] == kUnknown) continue;
    if (values[i] < low) low = values[i];
    if (values[i] > high) high = values[i];
  }
  if (low > high) {
    label(c, bold, "No data", x, y + 9);
    return;
  }
  low = int(floorf(low / 4.0f));
  high = int(ceilf(high / 4.0f));
  if (high - low < 2) { --low; ++high; }
  const int freeze = ui.fahrenheit ? 32 : 0;
  const int start = x - 30, end = x + 80;
  auto ordinate = [&](int q) { return y + 21 - (q - low * 4) * 52 / ((high - low) * 4); };
  for (int level : {low, high}) {
    char mark[8];
    snprintf(mark, sizeof(mark), "%d", level);
    label(c, small, mark, start - 8, ordinate(level * 4) + 6, GxEPD_BLACK, Align::Right);
    c.drawFastHLine(start, ordinate(level * 4), end - start, GxEPD_BLACK);
  }
  if (low <= freeze && freeze <= high) {
    for (int xx = start; xx < end; xx += 11)
      c.fillRect(xx, ordinate(freeze * 4) - 1, 7, 3, GxEPD_BLUE);
  }
  // A gap is an unobserved 15-minute bucket, not a constant temperature.
  int prevX = 0, prevY = 0;
  for (int i = 0; i <= count; ++i) {
    if (values[i] == kUnknown) { prevX = 0; continue; }
    const int xx = start + (end - start) * i / count;
    const int yy = ordinate(values[i]);
    if (prevX) {
      for (int dy = -1; dy <= 1; ++dy)
        c.drawLine(prevX, prevY + dy, xx, yy + dy, GxEPD_BLACK);
    }
    c.fillCircle(xx, yy, i == count ? 5 : 2,
                 i < count ? GxEPD_BLACK : values[i] <= freeze * 4 ? GxEPD_RED : GxEPD_BLUE);
    prevX = xx;
    prevY = yy;
  }
}

inline void tileValue(Adafruit_GFX& c, int x, int y, const char* value,
                      uint16_t color = GxEPD_BLACK) {
  if (!value[0]) value = "?";
  for (auto font : {&jumbo, &large, &bold, &small}) {
    if (font != &small && measure(c, *font, value).w > 169) continue;
    label(c, *font, value, x, y + measure(c, *font, "0").h / 2, color, Align::Center, 169);
    break;
  }
}

inline void plantTile(Adafruit_GFX& c, int x, int y, const TileSettings& ui) {
  block(c, x, y, "Plant light");
  if (ui.minutes == kUnknown) {
    tileValue(c, x, y, "?");
    return;
  }
  char duration[14];
  snprintf(duration, sizeof(duration), "%dh %02dm", ui.minutes / 60, ui.minutes % 60);
  tileValue(c, x, y - 5, duration, ui.goal && ui.minutes >= ui.goal ? GxEPD_GREEN : GxEPD_BLACK);
  if (ui.goal) {
    const int width = ui.minutes >= ui.goal ? 144 : ui.minutes * 144 / ui.goal;
    c.fillRect(x - 72, y + 21, 144, 6, GxEPD_BLACK);
    if (width) c.fillRect(x - 72, y + 21, width, 6, GxEPD_GREEN);
  }
}

inline void printerTile(Adafruit_GFX& c, int x, int y, const TileSettings& ui) {
  if (ui.printMinutes) {
    block(c, x, y, "Print time left");
    char duration[12];
    const unsigned minutes = ui.printMinutes;
    if (minutes < 60) snprintf(duration, sizeof(duration), "%um", minutes);
    else snprintf(duration, sizeof(duration), "%uh %02um", minutes / 60, minutes % 60);
    tileValue(c, x, y, duration, GxEPD_BLUE);
    return;
  }
  block(c, x, y, "3D Printer");
  switch (ui.printer) {
    case PrinterState::Idle:     tileValue(c, x, y, "Idle"); break;
    case PrinterState::Printing: tileValue(c, x, y, "Printing", GxEPD_BLUE); break;
    case PrinterState::Paused:   tileValue(c, x, y, "Paused"); break;
    case PrinterState::Error:    tileValue(c, x, y, "Error", GxEPD_RED); break;
    case PrinterState::None:     tileValue(c, x, y, "?"); break;
  }
}

inline void adaptiveTile(Adafruit_GFX& c, int x, int y, Tile tile, const Snapshot& s,
                         const GarageHistory* history) {
  const auto& ui = s.ui;
  switch (tile) {
    case Tile::Date:
      block(c, x, y, "Today");
      tileValue(c, x, y, s.shortDate);
      break;
    case Tile::Today:    forecastTile(c, x, y, s.forecast[0], false); break;
    case Tile::Tomorrow: forecastTile(c, x, y, s.forecast[1], true); break;
    case Tile::Kitchen:  roomTile(c, x, y, s.rooms[0], "Kitchen"); break;
    case Tile::Lab:      roomTile(c, x, y, s.rooms[1], "Lab"); break;
    case Tile::Trend:    plotGarage(c, x, y, ui, history); break;
    case Tile::Plants:   plantTile(c, x, y, ui); break;
    case Tile::Printer:  printerTile(c, x, y, ui); break;
    case Tile::Sun:
      block(c, x, y, ui.rise ? "Sunrise" : "Sunset");
      tileValue(c, x, y, ui.sun);
      break;
    case Tile::Precip:
      block(c, x, y, !ui.precip[0] ? "Precipitation" : ui.snow ? "Snow likely" : "Rain likely");
      tileValue(c, x, y, ui.precip, GxEPD_BLUE);
      break;
    case Tile::Wash:
      block(c, x, y, ui.done ? "Dishes done" : ui.wash[0] ? "Dishes ETA" : "Dishwasher");
      tileValue(c, x, y, !ui.done && !ui.wash[0] ? "Running" : ui.wash,
                ui.done ? GxEPD_GREEN : GxEPD_BLACK);
      break;
    case Tile::Garage: {
      block(c, x, y, "Garage RH");
      char rh[8] = "?";
      if (s.rooms[2][1] != kUnknown) snprintf(rh, sizeof(rh), "%d%%", s.rooms[2][1]);
      tileValue(c, x, y, rh, GxEPD_BLUE);
      break;
    }
    case Tile::Blank: break;
  }
}

inline void adaptiveGrid(Adafruit_GFX& c, const Snapshot& s, const GarageHistory* history,
                         const char* footer, bool forecast) {
  static constexpr Tile outlook[] = {Tile::Today, Tile::Tomorrow, Tile::Sun,
                                     Tile::Precip, Tile::Garage, Tile::Trend};
  for (int i = 0; i < 6; ++i) {
    const int y = i < 3 ? (footer[0] ? 228 : 236) : (footer[0] ? 347 : 361);
    adaptiveTile(c, columnX[i % 3], y, forecast ? outlook[i] : s.ui.tiles[i], s, history);
  }
  if (footer[0]) label(c, bold, footer, 300, 439, GxEPD_WHITE, Align::Center, 570);
}

}  // namespace dashboard

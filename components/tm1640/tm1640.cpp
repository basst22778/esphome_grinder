#include "tm1640.h"
#include <cmath>
#include <cstring>
#include "esphome/core/log.h"

namespace esphome {
namespace tm1640 {

static const char *const TAG = "tm1640";
static const uint8_t CMD_DATA_AUTO = 0x40;  // Adresse automatisch erhöhen
static const uint8_t CMD_ADDRESS = 0xC0;
static const uint8_t CMD_DISPLAY_ON = 0x88;  // + Helligkeit 0..7
static const uint32_t DELAY_US = 5;

// 3x5-Ziffern, Bit 2 = linke Spalte
static const uint8_t FONT[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7},
};

void TM1640::setup() {
  this->clk_->setup();
  this->din_->setup();
  this->clk_->digital_write(true);
  this->din_->digital_write(true);
  this->flush_();
}

void TM1640::dump_config() {
  LOG_DISPLAY("", "TM1640 8x8", this);
  LOG_PIN("  CLK: ", this->clk_);
  LOG_PIN("  DIN: ", this->din_);
  ESP_LOGCONFIG(TAG, "  Helligkeit: %u/7", this->intensity_);
  LOG_UPDATE_INTERVAL(this);
}

void TM1640::update() {
  if (this->tm_writer_) {
    memset(this->rows_, 0, sizeof(this->rows_));
    this->intensity_ = this->grund_;
    this->tm_writer_(*this);
  } else {
    this->do_update_();
  }
  this->flush_();
}

void TM1640::fill(Color color) { memset(this->rows_, color.is_on() ? 0xFF : 0x00, sizeof(this->rows_)); }

void TM1640::draw_absolute_pixel_internal(int x, int y, Color color) {
  if (x < 0 || x > 7 || y < 0 || y > 7)
    return;
  if (this->flip_x_)
    x = 7 - x;
  if (color.is_on()) {
    this->rows_[y] |= (1 << x);
  } else {
    this->rows_[y] &= ~(1 << x);
  }
}

void TM1640::digit(int x, int y, uint8_t value) {
  if (value > 9)
    return;
  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 3; c++) {
      if (FONT[value][r] & (4 >> c))
        this->draw_pixel_at(x + c, y + r, display::COLOR_ON);
    }
  }
}

void TM1640::seconds(float value) {
  if (!(value > 0.0f))
    value = 0.0f;
  int tenths = value > 99.0f ? 990 : (int) lroundf(value * 10.0f);
  if (tenths < 100) {
    this->digit(0, 1, tenths / 10);
    this->draw_pixel_at(3, 5, display::COLOR_ON);
    this->digit(5, 1, tenths % 10);
  } else {
    int s = (tenths + 5) / 10;
    this->digit(0, 1, s / 10);
    this->digit(5, 1, s % 10);
  }
}

// Ordnet 0..63 fest, aber verstreut neu zu (jeder Wert genau einmal)
static uint8_t scatter(uint8_t i) {
  i = (i * 29 + 17) & 63;
  i ^= i >> 3;
  i = (i * 43 + 5) & 63;
  i ^= i >> 2;
  return (i * 21 + 9) & 63;
}

void TM1640::blocks(float remaining, float total, uint8_t style) {
  if (!(total > 0.0f) || !(remaining > 0.0f))
    return;
  int lit = remaining >= total ? 64 : (int) ceilf(64.0f * remaining / total);
  for (int i = 64 - lit; i < 64; i++) {
    uint8_t p = style == 1 ? scatter(i) : i;
    this->draw_pixel_at(p % 8, p / 8, display::COLOR_ON);
  }
}

// 6 Spiele, je 16 Steine mit 4 Feldern (Index = y * 8 + x), in Fallreihenfolge.
// Jeder Stein liegt vollständig auf, es entstehen nie Löcher.
static const uint8_t GAMES[6][16][4] = {
    {{56, 57, 58, 59}, {62, 47, 55, 63}, {40, 48, 49, 50}, {32, 25, 33, 41}, {8, 16, 24, 17}, {60, 53, 61, 54}, {42, 43, 51, 52}, {28, 36, 44, 45}, {18, 26, 34, 35}, {0, 1, 9, 10}, {11, 19, 27, 20}, {29, 37, 38, 46}, {30, 23, 31, 39}, {5, 13, 21, 22}, {2, 3, 4, 12}, {6, 14, 7, 15}},
    {{48, 56, 57, 58}, {49, 50, 51, 59}, {60, 53, 61, 62}, {44, 52, 37, 45}, {19, 27, 35, 43}, {20, 28, 36, 29}, {46, 54, 55, 63}, {21, 22, 30, 38}, {23, 31, 39, 47}, {4, 12, 5, 13}, {6, 14, 7, 15}, {24, 32, 40, 41}, {25, 33, 34, 42}, {0, 8, 16, 17}, {9, 10, 18, 26}, {1, 2, 3, 11}},
    {{59, 60, 53, 61}, {54, 62, 55, 63}, {46, 31, 39, 47}, {56, 49, 57, 58}, {14, 22, 30, 38}, {6, 7, 15, 23}, {40, 48, 33, 41}, {8, 16, 24, 32}, {42, 50, 51, 52}, {44, 29, 37, 45}, {34, 35, 43, 36}, {26, 19, 27, 28}, {17, 25, 10, 18}, {20, 5, 13, 21}, {3, 11, 4, 12}, {0, 1, 9, 2}},
    {{40, 48, 56, 57}, {32, 33, 41, 49}, {51, 59, 52, 60}, {0, 8, 16, 24}, {61, 62, 55, 63}, {42, 50, 58, 43}, {46, 54, 39, 47}, {37, 45, 53, 38}, {29, 14, 22, 30}, {5, 13, 21, 6}, {27, 35, 36, 44}, {7, 15, 23, 31}, {19, 12, 20, 28}, {17, 25, 26, 34}, {1, 9, 10, 18}, {2, 3, 11, 4}},
    {{57, 58, 59, 60}, {54, 62, 55, 63}, {38, 46, 39, 47}, {40, 48, 56, 49}, {32, 25, 33, 41}, {51, 52, 53, 61}, {44, 29, 37, 45}, {7, 15, 23, 31}, {42, 50, 35, 43}, {20, 28, 36, 21}, {8, 16, 24, 17}, {18, 26, 34, 27}, {0, 1, 9, 10}, {13, 14, 22, 30}, {2, 3, 11, 19}, {4, 12, 5, 6}},
    {{56, 41, 49, 57}, {32, 40, 48, 33}, {16, 24, 17, 25}, {59, 60, 61, 62}, {52, 37, 45, 53}, {34, 42, 50, 58}, {54, 47, 55, 63}, {43, 51, 36, 44}, {9, 10, 18, 26}, {38, 46, 31, 39}, {29, 14, 22, 30}, {19, 27, 35, 28}, {6, 7, 15, 23}, {0, 8, 1, 2}, {12, 20, 13, 21}, {3, 11, 4, 5}},
};

void TM1640::tetris(float remaining, float total, uint32_t game) {
  if (!(total > 0.0f))
    return;
  float done = 1.0f - remaining / total;
  if (!(done > 0.0f))
    done = 0.0f;
  if (done > 1.0f)
    done = 1.0f;
  const float pos = done * 16.0f;
  const int current = (int) pos;  // 16 = alle gelandet
  const auto &pieces = GAMES[game % 6];
  for (int k = 0; k < current && k < 16; k++) {
    for (uint8_t cell : pieces[k])
      this->draw_pixel_at(cell % 8, cell / 8, display::COLOR_ON);
  }
  if (current >= 16)
    return;
  // Fallender Stein: startet knapp über dem Rand und fällt zeilenweise
  int bottom = 0;
  for (uint8_t cell : pieces[current])
    bottom = cell / 8 > bottom ? cell / 8 : bottom;
  const int lift = (int) ceilf((bottom + 1) * (1.0f - (pos - current)));
  for (uint8_t cell : pieces[current]) {
    int y = cell / 8 - lift;
    if (y >= 0)
      this->draw_pixel_at(cell % 8, y, display::COLOR_ON);
  }
}

void TM1640::shooter(float remaining, float total, uint32_t game) {
  if (!(total > 0.0f) || !(remaining > 0.0f))
    return;
  float done = 1.0f - remaining / total;
  if (!(done > 0.0f))
    done = 0.0f;
  const float pos = done * 12.0f;
  const int current = (int) pos > 11 ? 11 : (int) pos;
  const float t = pos - current;  // 0..1 innerhalb eines Abschusses

  // Abschussfolge nachspielen: 4 Spalten mit je 3 Angreifern, immer der unterste zuerst
  uint8_t alive[4] = {3, 3, 3, 3};
  uint32_t rnd = game * 2654435761u + 12345u;
  int column = 0, row = 0, gun_from = 3, gun_to = 3;
  for (int k = 0; k <= current; k++) {
    rnd = rnd * 1103515245u + 12345u;
    column = (rnd >> 16) & 3;
    while (alive[column] == 0)
      column = (column + 1) & 3;
    row = --alive[column];
    gun_from = gun_to;
    gun_to = column * 2 + (k & 1);
  }
  const int shift = current & 1;  // Flotte rückt bei jedem Abschuss hin und her
  const int target_y = row * 2;

  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < alive[c]; r++)
      this->draw_pixel_at(c * 2 + shift, r * 2, display::COLOR_ON);
  }
  // Kanone fährt in den ersten 35 % unter das Ziel
  float drive = t / 0.35f;
  if (drive > 1.0f)
    drive = 1.0f;
  const int gun = (int) lroundf(gun_from + (gun_to - gun_from) * drive);
  this->draw_pixel_at(gun, 6, display::COLOR_ON);
  for (int x = gun - 1; x <= gun + 1; x++)
    this->draw_pixel_at(x, 7, display::COLOR_ON);

  if (t < 0.80f) {
    this->draw_pixel_at(gun_to, target_y, display::COLOR_ON);
    if (t >= 0.35f) {  // Schuss
      const int y = 5 - (int) ((t - 0.35f) / 0.45f * (5 - target_y));
      this->draw_pixel_at(gun_to, y, display::COLOR_ON);
    }
  } else {  // Treffer
    this->draw_pixel_at(gun_to - 1, target_y, display::COLOR_ON);
    this->draw_pixel_at(gun_to + 1, target_y, display::COLOR_ON);
    this->draw_pixel_at(gun_to, target_y - 1, display::COLOR_ON);
    this->draw_pixel_at(gun_to, target_y + 1, display::COLOR_ON);
  }
}

void TM1640::cup(uint32_t frame) {
  // Bit 7 = linke Spalte
  static const uint8_t STEAM[2][2] = {{0x48, 0x24}, {0x24, 0x48}};
  static const uint8_t BODY[5] = {0xFC, 0xFF, 0xFD, 0xFF, 0x78};
  for (int y = 0; y < 8; y++) {
    const uint8_t bits = y < 2 ? STEAM[frame & 1][y] : (y == 2 ? 0 : BODY[y - 3]);
    for (int x = 0; x < 8; x++) {
      if (bits & (0x80 >> x))
        this->draw_pixel_at(x, y, display::COLOR_ON);
    }
  }
}

void TM1640::tetris_clear(float progress) {
  int gone = (int) (progress * 5.0f);  // 0..4 Spalten je Seite
  for (int x = 0; x < 8; x++) {
    int from_center = x < 4 ? 3 - x : x - 4;
    if (from_center < gone)
      continue;
    for (int y = 0; y < 8; y++)
      this->draw_pixel_at(x, y, display::COLOR_ON);
  }
}

void TM1640::siebtraeger(float remaining, float total, bool doppelt, uint32_t zeit_ms) {
  // Korb: Wände x 0 und 5, Zeilen 2 bis 4, Boden Zeile 5, Griff nach rechts in Zeile 3
  static const uint8_t KORB[][2] = {{0, 2}, {0, 3}, {0, 4}, {5, 2}, {5, 3}, {5, 4}, {1, 5},
                                    {2, 5}, {3, 5}, {4, 5}, {6, 3}, {7, 3}};
  static const uint8_t EINFACH[][2] = {{2, 6}, {3, 6}, {2, 7}, {3, 7}};
  static const uint8_t DOPPELT[][2] = {{1, 6}, {2, 6}, {3, 6}, {4, 6}, {1, 7}, {4, 7}};
  // Füllreihenfolge: von unten nach oben, zuletzt der Hügel in Zeile 1
  static const uint8_t FUELL[14][2] = {{1, 4}, {2, 4}, {3, 4}, {4, 4}, {1, 3}, {2, 3}, {3, 3},
                                       {4, 3}, {1, 2}, {2, 2}, {3, 2}, {4, 2}, {2, 1}, {3, 1}};
  for (const auto &p : KORB)
    this->draw_pixel_at(p[0], p[1], display::COLOR_ON);
  if (doppelt) {
    for (const auto &p : DOPPELT)
      this->draw_pixel_at(p[0], p[1], display::COLOR_ON);
  } else {
    for (const auto &p : EINFACH)
      this->draw_pixel_at(p[0], p[1], display::COLOR_ON);
  }
  if (!(total > 0.0f))
    return;
  float done = 1.0f - remaining / total;
  if (!(done > 0.0f))
    done = 0.0f;
  if (done > 1.0f)
    done = 1.0f;
  const int n = (int) (done * 14.0f + 1e-4f);
  for (int i = 0; i < n && i < 14; i++)
    this->draw_pixel_at(FUELL[i][0], FUELL[i][1], display::COLOR_ON);
  if (done >= 1.0f)
    return;
  // Rieselndes Mehl über der Füllung, zwei Spalten abwechselnd, 12 Schritte pro Sekunde
  const int ober = n >= 12 ? 0 : (n >= 8 ? 1 : (n >= 4 ? 2 : 3));
  const uint32_t off = zeit_ms * 12 / 1000;
  for (int y = 0; y <= ober; y++) {
    if ((y + off) % 2 == 0)
      this->draw_pixel_at(2, y, display::COLOR_ON);
    if ((y + off + 1) % 2 == 0)
      this->draw_pixel_at(3, y, display::COLOR_ON);
  }
}

void TM1640::grafik(uint8_t nr, float remaining, float total, uint32_t zeit_ms) {
  if (!(total > 0.0f))
    return;
  float done = 1.0f - remaining / total;
  if (!(done > 0.0f))
    done = 0.0f;
  if (done > 1.0f)
    done = 1.0f;
  const float lauf = done * total;           // Sekunden seit Start
  const bool blink6 = (zeit_ms * 6 / 1000) % 2 == 0;
  auto px = [this](int x, int y) {
    if (x >= 0 && x < 8 && y >= 0 && y < 8)
      this->draw_pixel_at(x, y, display::COLOR_ON);
  };

  switch (nr % GRAFIK_ANZAHL) {
    case 0: {  // Rahmen schließt sich im Uhrzeigersinn, Mitte pulsiert
      static uint8_t RAND[28][2];
      static bool init = false;
      if (!init) {
        int i = 0;
        for (int x = 0; x < 8; x++) { RAND[i][0] = x; RAND[i++][1] = 0; }
        for (int y = 1; y < 8; y++) { RAND[i][0] = 7; RAND[i++][1] = y; }
        for (int x = 6; x >= 0; x--) { RAND[i][0] = x; RAND[i++][1] = 7; }
        for (int y = 6; y >= 1; y--) { RAND[i][0] = 0; RAND[i++][1] = y; }
        init = true;
      }
      const int n = (int) (done * 28.0f + 1e-4f);
      for (int i = 0; i < n && i < 28; i++)
        px(RAND[i][0], RAND[i][1]);
      if (n < 28 && blink6)
        px(RAND[n][0], RAND[n][1]);
      if ((zeit_ms / 500) % 2 == 0) {
        px(3, 3); px(4, 3); px(3, 4); px(4, 4);
      }
      break;
    }
    case 1: {  // Raster löst sich auf: Bayer-Reihenfolge, am Ende leer
      static const uint8_t BAYER[8][8] = {
          {0, 32, 8, 40, 2, 34, 10, 42},   {48, 16, 56, 24, 50, 18, 58, 26},
          {12, 44, 4, 36, 14, 46, 6, 38},  {60, 28, 52, 20, 62, 30, 54, 22},
          {3, 35, 11, 43, 1, 33, 9, 41},   {51, 19, 59, 27, 49, 17, 57, 25},
          {15, 47, 7, 39, 13, 45, 5, 37},  {63, 31, 55, 23, 61, 29, 53, 21}};
      const int n = (int) (done * 64.0f + 1e-4f);
      for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
          if (BAYER[y][x] >= n)
            px(x, y);
      break;
    }
    case 2: {  // Diagonale wandert von links oben nach rechts unten und füllt
      const int v = (int) (done * 15.0f + 1e-4f);
      for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
          const int d = x + y;
          if (d < v || (d == v && blink6))
            px(x, y);
        }
      break;
    }
    case 3: {  // Quadrat wächst aus der Mitte, Ring für Ring im Uhrzeigersinn
      static uint8_t ORD[64];
      static bool init = false;
      if (!init) {
        float key[64];
        for (int i = 0; i < 64; i++) {
          const float dx = (i % 8) - 3.5f, dy = (i / 8) - 3.5f;
          const float r = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
          float a = atan2f(dx, -dy);
          if (a < 0.0f)
            a += 6.2831853f;
          key[i] = r * 10.0f + a / 6.2831853f;
          ORD[i] = i;
        }
        for (int i = 1; i < 64; i++) {  // Einfügesortierung, einmalig
          const uint8_t o = ORD[i];
          int j = i - 1;
          while (j >= 0 && key[ORD[j]] > key[o]) {
            ORD[j + 1] = ORD[j];
            j--;
          }
          ORD[j + 1] = o;
        }
        init = true;
      }
      const int n = (int) (done * 64.0f + 1e-4f);
      for (int i = 0; i < n && i < 64; i++)
        px(ORD[i] % 8, ORD[i] / 8);
      break;
    }
    case 4: {  // Pixelregen: Pixel fallen und stapeln sich, Reihe für Reihe von unten
      static uint8_t ZIEL[64];
      static bool init = false;
      if (!init) {
        uint32_t rnd = 7;
        int i = 0;
        for (int y = 7; y >= 0; y--) {
          uint8_t xs[8] = {0, 1, 2, 3, 4, 5, 6, 7};
          for (int k = 7; k > 0; k--) {
            rnd = rnd * 1103515245u + 12345u;
            const int j = (rnd >> 16) % (k + 1);
            const uint8_t t = xs[k];
            xs[k] = xs[j];
            xs[j] = t;
          }
          for (uint8_t x : xs)
            ZIEL[i++] = y * 8 + x;
        }
        init = true;
      }
      const float fall = 0.35f;  // Fallzeit eines Pixels in Sekunden
      for (int i = 0; i < 64; i++) {
        const float landung = (i + 1) / 64.0f * total;
        const int x = ZIEL[i] % 8, y = ZIEL[i] / 8;
        if (lauf >= landung - 1e-4f) {
          px(x, y);
        } else if (lauf > landung - fall) {
          const float f = (lauf - (landung - fall)) / fall;
          px(x, (int) (f * y));
        }
      }
      break;
    }
  }
}

void TM1640::bereit(uint32_t zeit_ms) {
  this->draw_pixel_at(3, 3, display::COLOR_ON);
  this->draw_pixel_at(4, 3, display::COLOR_ON);
  this->draw_pixel_at(3, 4, display::COLOR_ON);
  this->draw_pixel_at(4, 4, display::COLOR_ON);
  const float welle = (sinf((zeit_ms % 4000) * (6.2831853f / 4000.0f)) + 1.0f) * 0.5f;  // 0..1
  this->intensity_ = (uint8_t) lroundf(welle * this->grund_);
}

// Start: DIN fällt bei CLK high. Stop: DIN steigt bei CLK high.
void TM1640::start_() {
  this->din_->digital_write(false);
  delayMicroseconds(DELAY_US);
  this->clk_->digital_write(false);
  delayMicroseconds(DELAY_US);
}

void TM1640::stop_() {
  this->din_->digital_write(false);
  delayMicroseconds(DELAY_US);
  this->clk_->digital_write(true);
  delayMicroseconds(DELAY_US);
  this->din_->digital_write(true);
  delayMicroseconds(DELAY_US);
}

void TM1640::write_byte_(uint8_t b) {  // LSB zuerst, Übernahme bei steigender Flanke
  for (uint8_t i = 0; i < 8; i++) {
    this->din_->digital_write((b >> i) & 1);
    delayMicroseconds(DELAY_US);
    this->clk_->digital_write(true);
    delayMicroseconds(DELAY_US);
    this->clk_->digital_write(false);
    delayMicroseconds(DELAY_US);
  }
}

void TM1640::flush_() {
  this->start_();
  this->write_byte_(CMD_DATA_AUTO);
  this->stop_();
  this->start_();
  this->write_byte_(CMD_ADDRESS);
  for (uint8_t row : this->rows_)
    this->write_byte_(row);
  this->stop_();
  this->start_();
  this->write_byte_(CMD_DISPLAY_ON | this->intensity_);
  this->stop_();
}

}  // namespace tm1640
}  // namespace esphome

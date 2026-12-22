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

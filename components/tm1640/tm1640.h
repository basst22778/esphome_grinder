#pragma once
#include <functional>
#include "esphome/components/display/display_buffer.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"

namespace esphome {
namespace tm1640 {

// 8x8-LED-Matrix mit TM1640 / AiP1640 (z. B. WeMos D1 mini Matrix LED Shield)
class TM1640 : public display::DisplayBuffer {
 public:
  void set_clk_pin(GPIOPin *pin) { this->clk_ = pin; }
  void set_din_pin(GPIOPin *pin) { this->din_ = pin; }
  void set_intensity(uint8_t v) { this->grund_ = this->intensity_ = v > 7 ? 7 : v; }
  void set_flip_x(bool v) { this->flip_x_ = v; }
  void set_tm1640_writer(std::function<void(TM1640 &)> &&w) { this->tm_writer_ = std::move(w); }

  void setup() override;
  void update() override;
  void dump_config() override;
  void fill(Color color) override;
  float get_setup_priority() const override { return setup_priority::PROCESSOR; }
  display::DisplayType get_display_type() override { return display::DisplayType::DISPLAY_TYPE_BINARY; }

  // Eine Ziffer (3x5) zeichnen, obere linke Ecke bei x/y
  void digit(int x, int y, uint8_t value);
  // Sekunden: unter 10 als "8.5", ab 10 ganzzahlig, maximal 99
  void seconds(float value);
  // 64 Blöcke, die mit der Restzeit verschwinden.
  // style 0: reihenweise von oben, style 1: verstreut
  void blocks(float remaining, float total, uint8_t style = 0);
  // 16 Tetris-Steine füllen die Fläche, der letzte landet mit Ablauf der Zeit.
  // game wählt eine von 6 Stapelfolgen
  void tetris(float remaining, float total, uint32_t game = 0);
  // Weltraum-Shooter: 12 Angreifer, der letzte fällt mit Ablauf der Zeit.
  // game ändert die Abschussreihenfolge
  void shooter(float remaining, float total, uint32_t game = 0);
  // Dampfende Tasse als Fertig-Anzeige, frame 0/1 im Wechsel
  void cup(uint32_t frame);
  // Abräumen von der Mitte nach außen, progress 0..1
  void tetris_clear(float progress);
  // Siebträger füllt sich, voll mit kleinem Hügel bei Ablauf der Zeit.
  // doppelt: zwei Ausläufe statt einem. zeit_ms treibt das rieselnde Mehl
  void siebtraeger(float remaining, float total, bool doppelt, uint32_t zeit_ms);
  // Grafische Animationen, laufen genau die Mahlzeit und sind bei Ablauf fertig.
  // nr 0 Rahmen, 1 Raster löst sich auf, 2 Diagonale, 3 Quadrat wächst, 4 Pixelregen
  void grafik(uint8_t nr, float remaining, float total, uint32_t zeit_ms);
  static constexpr uint8_t GRAFIK_ANZAHL = 5;
  // Bereit: 2x2 in der Mitte, die ganze Matrix atmet in 8 Stufen (Periode 4 s).
  // Gilt nur für dieses Bild, beim nächsten Bild wieder die eingestellte Helligkeit
  void bereit(uint32_t zeit_ms);

 protected:
  void draw_absolute_pixel_internal(int x, int y, Color color) override;
  int get_width_internal() override { return 8; }
  int get_height_internal() override { return 8; }
  void start_();
  void stop_();
  void write_byte_(uint8_t b);
  void flush_();

  GPIOPin *clk_{nullptr};
  GPIOPin *din_{nullptr};
  uint8_t intensity_{7};
  uint8_t grund_{7};  // eingestellte Helligkeit, intensity_ ist die des aktuellen Bilds
  bool flip_x_{false};
  uint8_t rows_[8]{};
  std::function<void(TM1640 &)> tm_writer_{};
};

}  // namespace tm1640
}  // namespace esphome

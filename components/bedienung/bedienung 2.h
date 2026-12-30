// Bedienlogik der Kaffeemühle: zwei Taster, keine Abhängigkeit von ESPHome.
// Schaltet selbst nichts. mahlt() sagt nur, ob gemahlen werden soll.
//
// Bereit:      kurz drücken = mahlen (links einfach, rechts doppelt), lang drücken = Zeit einstellen
// Mahlt:       jeder Druck stoppt sofort
// Einstellen:  links kürzer, rechts länger, gedrückt halten = durchlaufen
//              nach 3 s ohne Eingabe wird gespeichert
#pragma once
#include <cstdint>

class Bedienung {
 public:
  enum Zustand : uint8_t { BEREIT, MAHLT, FERTIG, GESTOPPT, EINSTELLEN };
  enum Taste : uint8_t { LINKS = 0, RECHTS = 1 };

  static constexpr uint32_t LANG_MS = 1000;        // ab hier gilt ein Druck als lang
  static constexpr uint32_t SPERRE_MS = 500;       // nach dem Mahlen: zu spätes Stoppen startet nicht neu
  static constexpr uint32_t FERTIG_MS = 500;       // Zustand fertig, Matrix dabei schon dunkel
  static constexpr uint32_t GESTOPPT_MS = 1500;    // Dauer der Restzeitanzeige nach Abbruch
  static constexpr uint32_t SPEICHERN_MS = 3000;   // Einstellen endet nach dieser Pause
  static constexpr uint32_t HALTEN_MS = 500;       // Durchlauf beginnt
  static constexpr uint32_t SCHRITT_MS = 100;      // Tempo des Durchlaufs
  static constexpr int MIN_ZEHNTEL = 10;           // 1,0 s
  static constexpr int MAX_ZEHNTEL = 150;          // 15,0 s, zugleich die feste Maximallaufzeit

  void zeit_setzen(uint8_t bezug, int zehntel) { this->zeit_[bezug & 1] = begrenzt_(zehntel); }
  int zeit_zehntel(uint8_t bezug) const { return this->zeit_[bezug & 1]; }

  void gedrueckt(uint8_t taste, uint32_t jetzt) {
    taste &= 1;
    this->unten_[taste] = true;
    this->scharf_[taste] = false;
    this->seit_[taste] = jetzt;
    switch (this->zustand_) {
      case MAHLT:
        this->rest_beim_stopp_ = this->rest(jetzt);
        this->wechsel_(GESTOPPT, jetzt);
        break;
      case EINSTELLEN:
        this->verstellen_(taste, jetzt);
        this->scharf_[taste] = true;
        break;
      case FERTIG:
      case GESTOPPT:
        if (jetzt - this->zustand_seit_ < SPERRE_MS)
          break;
        [[fallthrough]];  // danach wie im Zustand BEREIT
      case BEREIT:
        // Beide zusammen: keine eindeutige Absicht, also nichts tun
        if (this->unten_[taste ^ 1]) {
          this->scharf_[taste ^ 1] = false;
        } else {
          this->scharf_[taste] = true;
        }
        break;
    }
  }

  void losgelassen(uint8_t taste, uint32_t jetzt) {
    taste &= 1;
    const bool start = this->unten_[taste] && this->scharf_[taste] && this->zustand_ != EINSTELLEN &&
                       this->zustand_ != MAHLT && jetzt - this->seit_[taste] < LANG_MS;
    this->unten_[taste] = false;
    this->scharf_[taste] = false;
    if (start) {
      this->bezug_ = taste;
      this->spiel_++;
      this->wechsel_(MAHLT, jetzt);
    }
  }

  // Start von außen (Home Assistant). Nur wenn bereit und kein Taster gedrückt ist.
  bool starten(uint8_t bezug, uint32_t jetzt) {
    if (this->unten_[LINKS] || this->unten_[RECHTS])
      return false;
    const bool frei = this->zustand_ == BEREIT ||
                      ((this->zustand_ == FERTIG || this->zustand_ == GESTOPPT) && jetzt - this->zustand_seit_ >= SPERRE_MS);
    if (!frei)
      return false;
    this->bezug_ = bezug & 1;
    this->spiel_++;
    this->wechsel_(MAHLT, jetzt);
    return true;
  }

  // Stopp von außen, wirkt wie ein Tastendruck während des Mahlens
  void stoppen(uint32_t jetzt) {
    if (this->zustand_ != MAHLT)
      return;
    this->rest_beim_stopp_ = this->rest(jetzt);
    this->wechsel_(GESTOPPT, jetzt);
  }

  // Regelmäßig aufrufen, z. B. alle 10 ms
  void takt(uint32_t jetzt) {
    const uint32_t dauer = jetzt - this->zustand_seit_;
    switch (this->zustand_) {
      case MAHLT:
        if (dauer >= (uint32_t) this->zeit_[this->bezug_] * 100)
          this->wechsel_(FERTIG, jetzt);
        return;
      case EINSTELLEN:
        for (uint8_t t = 0; t < 2; t++) {
          if (this->unten_[t] && this->scharf_[t] && !this->unten_[t ^ 1] && jetzt - this->seit_[t] >= HALTEN_MS &&
              jetzt - this->eingabe_ >= SCHRITT_MS)
            this->verstellen_(t, jetzt);
        }
        if (jetzt - this->eingabe_ >= SPEICHERN_MS) {
          this->speichern_ = true;
          this->scharf_[LINKS] = this->scharf_[RECHTS] = false;
          this->wechsel_(BEREIT, jetzt);
        }
        return;
      case FERTIG:
        if (dauer >= FERTIG_MS)
          this->wechsel_(BEREIT, jetzt);
        break;
      case GESTOPPT:
        if (dauer >= GESTOPPT_MS)
          this->wechsel_(BEREIT, jetzt);
        break;
      case BEREIT:
        break;
    }
    for (uint8_t t = 0; t < 2; t++) {
      if (this->unten_[t] && this->scharf_[t] && jetzt - this->seit_[t] >= LANG_MS) {
        this->scharf_[t] = false;  // erst loslassen, dann verstellen
        this->bezug_ = t;
        this->eingabe_ = jetzt;
        this->wechsel_(EINSTELLEN, jetzt);
        return;
      }
    }
  }

  bool mahlt() const { return this->zustand_ == MAHLT; }
  Zustand zustand() const { return this->zustand_; }
  uint8_t bezug() const { return this->bezug_; }
  uint32_t spiel() const { return this->spiel_; }
  float gesamt() const { return this->zeit_[this->bezug_] / 10.0f; }
  float seit(uint32_t jetzt) const { return (jetzt - this->zustand_seit_) / 1000.0f; }
  float rest(uint32_t jetzt) const {
    const float r = this->gesamt() - this->seit(jetzt);
    return r > 0.0f ? r : 0.0f;
  }
  float rest_beim_stopp() const { return this->rest_beim_stopp_; }

  // Einmal true, wenn neue Zeiten gespeichert werden sollen
  bool speichern_faellig() {
    const bool f = this->speichern_;
    this->speichern_ = false;
    return f;
  }

  // Helligkeit der Taster-LED, 0 bis 1
  float led(uint8_t taste, uint32_t jetzt) const {
    switch (this->zustand_) {
      case MAHLT:
        return taste == this->bezug_ ? 1.0f : 0.0f;
      case EINSTELLEN:  // der eingestellte Bezug blinkt
        return taste == this->bezug_ && (jetzt / 250) % 2 == 0 ? 1.0f : 0.0f;
      default:
        return 0.15f;
    }
  }

 protected:
  static int begrenzt_(int z) { return z < MIN_ZEHNTEL ? MIN_ZEHNTEL : (z > MAX_ZEHNTEL ? MAX_ZEHNTEL : z); }
  void verstellen_(uint8_t taste, uint32_t jetzt) {
    this->zeit_setzen(this->bezug_, this->zeit_[this->bezug_] + (taste == RECHTS ? 1 : -1));
    this->eingabe_ = jetzt;
  }
  void wechsel_(Zustand z, uint32_t jetzt) {
    this->zustand_ = z;
    this->zustand_seit_ = jetzt;
  }

  Zustand zustand_{BEREIT};
  uint32_t zustand_seit_{0};
  uint32_t eingabe_{0};
  uint32_t seit_[2]{0, 0};
  bool unten_[2]{false, false};
  bool scharf_[2]{false, false};
  bool speichern_{false};
  uint8_t bezug_{LINKS};
  uint32_t spiel_{0};
  int zeit_[2]{85, 150};
  float rest_beim_stopp_{0.0f};
};

// Die eine Instanz, die in den Lambdas der YAML-Datei benutzt wird
inline Bedienung bedienung;

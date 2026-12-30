// Bedienlogik der Kaffeemühle: zwei Taster, keine Abhängigkeit von ESPHome.
// Schaltet selbst nichts. mahlt() sagt nur, ob gemahlen werden soll.
//
// Bereit:      links          = Start mit der gewählten Menge
//              rechts kurz    = Auswahl 1 Tasse / 2 Tassen wechseln
//              rechts 3 s     = Zeit der gewählten Menge einstellen
// Mahlt:       links stoppt, rechts stoppt ebenfalls (Sicherheit: jeder Druck stoppt)
// Einstellen:  links kürzer, rechts länger in 0,1-s-Schritten,
//              gedrückt halten = 10 Schritte pro Sekunde,
//              nach 5 s ohne Eingabe wird gespeichert, zurück zu Bereit
// Balken:      lang_fortschritt() beim Halten rechts (ab 0,4 s), speichern_rest() im Zeitmenü (nach 1 s Pause)
#pragma once
#include <cstdint>

class Bedienung {
 public:
  enum Zustand : uint8_t { BEREIT, MAHLT, FERTIG, GESTOPPT, EINSTELLEN };
  enum Taste : uint8_t { LINKS = 0, RECHTS = 1 };
  enum Menge : uint8_t { EINE = 0, ZWEI = 1 };  // gleiche Werte wie früher LINKS/RECHTS

  static constexpr uint32_t LANG_MS = 3000;        // rechts so lange halten = Zeit einstellen
  static constexpr uint32_t SPERRE_MS = 500;       // nach dem Mahlen: zu spätes Stoppen startet nicht neu
  static constexpr uint32_t FERTIG_MS = 500;       // Zustand fertig, Matrix dabei schon dunkel
  static constexpr uint32_t GESTOPPT_MS = 1500;    // Dauer der Restzeitanzeige nach Abbruch
  static constexpr uint32_t AUSWAHL_MS = 1000;     // so lange zeigt die Matrix 1 oder 2 nach dem Wechsel
  static constexpr uint32_t SPEICHERN_MS = 5000;   // Einstellen endet nach dieser Pause
  static constexpr uint32_t HALTEN_MS = 500;       // Durchlauf beginnt
  static constexpr uint32_t SCHRITT_MS = 100;      // 10 Schritte pro Sekunde
  static constexpr uint32_t BALKEN_HALTEN_MS = 400;   // Balken beim Halten rechts erst ab hier, kein Aufblitzen beim Klick
  static constexpr uint32_t BALKEN_MENUE_MS = 1000;   // Countdown-Balken im Zeitmenü erst nach dieser Pause
  static constexpr uint32_t BLINK_MS = 250;           // LED links blinkt beim Mahlen
  static constexpr int MIN_ZEHNTEL = 10;           // 1,0 s
  static constexpr int MAX_ZEHNTEL = 150;          // 15,0 s, zugleich die feste Maximallaufzeit

  void zeit_setzen(uint8_t menge, int zehntel) { this->zeit_[menge & 1] = begrenzt_(zehntel); }
  int zeit_zehntel(uint8_t menge) const { return this->zeit_[menge & 1]; }

  void gedrueckt(uint8_t taste, uint32_t jetzt) {
    taste &= 1;
    this->unten_[taste] = true;
    this->scharf_[taste] = false;
    this->seit_[taste] = jetzt;
    switch (this->zustand_) {
      case MAHLT:  // jeder Druck stoppt
        this->rest_beim_stopp_ = this->rest(jetzt);
        this->wechsel_(GESTOPPT, jetzt);
        break;
      case EINSTELLEN:
        this->verstellen_(taste, jetzt);
        this->scharf_[taste] = true;  // für den Durchlauf beim Halten
        break;
      case FERTIG:
      case GESTOPPT:
        if (jetzt - this->zustand_seit_ < SPERRE_MS)
          break;
        [[fallthrough]];  // danach wie im Zustand BEREIT
      case BEREIT:
        if (this->unten_[taste ^ 1]) {  // beide zusammen: keine eindeutige Absicht
          this->scharf_[taste ^ 1] = false;
          break;
        }
        if (taste == LINKS) {
          this->starten_(this->auswahl_, jetzt);
        } else {
          this->scharf_[RECHTS] = true;  // kurz oder lang entscheidet sich beim Loslassen bzw. nach 3 s
        }
        break;
    }
  }

  void losgelassen(uint8_t taste, uint32_t jetzt) {
    taste &= 1;
    const bool kurz_rechts = taste == RECHTS && this->unten_[RECHTS] && this->scharf_[RECHTS] &&
                             this->zustand_ != EINSTELLEN && this->zustand_ != MAHLT &&
                             jetzt - this->seit_[RECHTS] < LANG_MS;
    this->unten_[taste] = false;
    this->scharf_[taste] = false;
    if (this->zustand_ == EINSTELLEN)
      this->eingabe_ = jetzt;  // Pause bis zum Speichern zählt ab dem Loslassen
    if (kurz_rechts) {
      this->auswahl_ ^= 1;
      this->auswahl_seit_ = jetzt;
      this->auswahl_gezeigt_ = true;
      if (this->zustand_ != BEREIT)
        this->wechsel_(BEREIT, jetzt);
    }
  }

  // Regelmäßig aufrufen, z. B. alle 10 ms
  void takt(uint32_t jetzt) {
    const uint32_t dauer = jetzt - this->zustand_seit_;
    if (this->auswahl_gezeigt_ && jetzt - this->auswahl_seit_ >= AUSWAHL_MS)
      this->auswahl_gezeigt_ = false;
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
        if (jetzt - this->eingabe_ >= SPEICHERN_MS && !this->unten_[LINKS] && !this->unten_[RECHTS]) {
          this->speichern_ = true;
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
    // Rechts 3 s gehalten: Zeit der gewählten Menge einstellen
    if (this->unten_[RECHTS] && this->scharf_[RECHTS] && !this->unten_[LINKS] && jetzt - this->seit_[RECHTS] >= LANG_MS) {
      this->scharf_[RECHTS] = false;  // erst loslassen, dann verstellen
      this->bezug_ = this->auswahl_;
      this->eingabe_ = jetzt;
      this->auswahl_gezeigt_ = false;
      this->wechsel_(EINSTELLEN, jetzt);
    }
  }

  // Start von außen (Home Assistant). Nur wenn bereit und kein Taster gedrückt ist.
  bool starten(uint8_t menge, uint32_t jetzt) {
    if (this->unten_[LINKS] || this->unten_[RECHTS])
      return false;
    const bool frei = this->zustand_ == BEREIT ||
                      ((this->zustand_ == FERTIG || this->zustand_ == GESTOPPT) && jetzt - this->zustand_seit_ >= SPERRE_MS);
    if (!frei)
      return false;
    this->auswahl_ = menge & 1;
    this->starten_(this->auswahl_, jetzt);
    return true;
  }

  // Stopp von außen, wirkt wie ein Tastendruck während des Mahlens
  void stoppen(uint32_t jetzt) {
    if (this->zustand_ != MAHLT)
      return;
    this->rest_beim_stopp_ = this->rest(jetzt);
    this->wechsel_(GESTOPPT, jetzt);
  }

  bool mahlt() const { return this->zustand_ == MAHLT; }
  Zustand zustand() const { return this->zustand_; }
  uint8_t bezug() const { return this->bezug_; }      // Menge des laufenden bzw. eingestellten Bezugs
  uint8_t auswahl() const { return this->auswahl_; }  // gewählte Menge im Zustand Bereit
  bool auswahl_anzeigen() const { return this->auswahl_gezeigt_; }
  uint32_t spiel() const { return this->spiel_; }
  float gesamt() const { return this->zeit_[this->bezug_] / 10.0f; }
  float seit(uint32_t jetzt) const { return (jetzt - this->zustand_seit_) / 1000.0f; }
  float rest(uint32_t jetzt) const {
    const float r = this->gesamt() - this->seit(jetzt);
    return r > 0.0f ? r : 0.0f;
  }
  float rest_beim_stopp() const { return this->rest_beim_stopp_; }

  // Fortschritt 0..1, solange rechts für das Zeitmenü gehalten wird (ab 0,4 s), sonst -1
  float lang_fortschritt(uint32_t jetzt) const {
    if (this->zustand_ == MAHLT || this->zustand_ == EINSTELLEN || !this->unten_[RECHTS] || !this->scharf_[RECHTS] ||
        this->unten_[LINKS])
      return -1.0f;
    const uint32_t gehalten = jetzt - this->seit_[RECHTS];
    if (gehalten < BALKEN_HALTEN_MS)
      return -1.0f;
    const float f = (gehalten - BALKEN_HALTEN_MS) / (float) (LANG_MS - BALKEN_HALTEN_MS);
    return f > 1.0f ? 1.0f : f;
  }

  // Im Zeitmenü: verbleibender Anteil 1..0 bis zum Speichern, sobald 1 s kein Taster gedrückt wurde, sonst -1
  float speichern_rest(uint32_t jetzt) const {
    if (this->zustand_ != EINSTELLEN || this->unten_[LINKS] || this->unten_[RECHTS])
      return -1.0f;
    const uint32_t pause = jetzt - this->eingabe_;
    if (pause < BALKEN_MENUE_MS)
      return -1.0f;
    const float r = 1.0f - (pause - BALKEN_MENUE_MS) / (float) (SPEICHERN_MS - BALKEN_MENUE_MS);
    return r > 0.0f ? r : 0.0f;
  }

  // Einmal true, wenn neue Zeiten gespeichert werden sollen
  bool speichern_faellig() {
    const bool f = this->speichern_;
    this->speichern_ = false;
    return f;
  }

  // Helligkeit der Taster-LED, 0 bis 1
  //   links:  leuchtet, blinkt beim Mahlen
  //   rechts: leuchtet, solange gedrückt
  //   Zeitmenü: beide blinken, ein gedrückter Taster leuchtet dauerhaft
  float led(uint8_t taste, uint32_t jetzt) const {
    taste &= 1;
    const bool blink = (jetzt / BLINK_MS) % 2 == 0;
    switch (this->zustand_) {
      case MAHLT:
        if (taste == LINKS)
          return blink ? 1.0f : 0.0f;
        return this->unten_[RECHTS] ? 1.0f : 0.0f;
      case EINSTELLEN:
        return this->unten_[taste] || blink ? 1.0f : 0.0f;
      default:
        if (taste == LINKS)
          return 1.0f;
        return this->unten_[RECHTS] ? 1.0f : 0.0f;
    }
  }

 protected:
  static int begrenzt_(int z) { return z < MIN_ZEHNTEL ? MIN_ZEHNTEL : (z > MAX_ZEHNTEL ? MAX_ZEHNTEL : z); }
  void starten_(uint8_t menge, uint32_t jetzt) {
    this->bezug_ = menge & 1;
    this->spiel_++;
    this->auswahl_gezeigt_ = false;
    this->wechsel_(MAHLT, jetzt);
  }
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
  uint32_t auswahl_seit_{0};
  bool unten_[2]{false, false};
  bool scharf_[2]{false, false};
  bool speichern_{false};
  bool auswahl_gezeigt_{false};
  uint8_t bezug_{EINE};
  uint8_t auswahl_{EINE};
  uint32_t spiel_{0};
  int zeit_[2]{85, 150};
  float rest_beim_stopp_{0.0f};
};

// Die eine Instanz, die in den Lambdas der YAML-Datei benutzt wird
inline Bedienung bedienung;

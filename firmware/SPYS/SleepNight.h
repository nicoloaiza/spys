// SleepNight.h — resumen de la noche: cuánto dormiste, despertares, respiración y pulso, y los cambios
// más destacados (subidas bruscas de pulso, respiración rápida o lenta, apneas, ratos sin datos).
//
// La noche empieza la primera vez que te duermes dentro del horario nocturno y termina cuando, ya fuera
// del horario, llevas 45 min sin dormir. Entonces se escribe el resumen en el historial (categoría "sue")
// y se avisa al webhook "resumen".
//
// Los datos no se descartan: se guardan tal como llegan. Lo que se señala son los cambios importantes.
// Pulso y respiración del radar son orientativos, no un dato médico.

#pragma once
#include <Arduino.h>
#include <vector>
#include "RadarLink.h"

static const uint32_t NIGHT_END_AWAKE_MS = 45UL * 60000;  // fuera del horario, 45 min sin dormir = fin de la noche
static const uint32_t VITAL_SAMPLE_MS = 30000;            // una muestra de pulso/respiración cada 30 s
static const uint32_t VITAL_GAP_MS = 10UL * 60000;        // dormido y sin datos 10 min = "rato sin datos"
static const uint8_t HEART_JUMP = 20;                     // cambio de pulso que se considera destacado

struct VitalStat {
  uint32_t sum = 0, n = 0;
  uint8_t mn = 255, mx = 0;
  void add(uint8_t v) {
    sum += v, n++;
    if (v < mn) mn = v;
    if (v > mx) mx = v;
  }
  String text(const char *unit) const {
    if (!n) return "sin datos";
    return String((sum + n / 2) / n) + unit + " (" + mn + "–" + mx + ")";
  }
};

class SleepNight {
public:
  bool active = false;

  // Llamar en cada vuelta de la tarea del radar. asleep = estado DORMIDO; night = dentro del horario.
  // Devuelve true cuando la noche termina: el texto queda en summary().
  bool tick(bool asleep, bool night, bool inBed, const RadarValues &v, uint32_t now) {
    if (!active) {
      if (!(asleep && night)) return false;
      start(now);
    }

    if (asleep && !wasAsleep_) {  // se durmió (otra vez)
      asleepSince_ = now;
      if (startEpoch_ == 0) startEpoch_ = time(nullptr);
    }
    if (!asleep && wasAsleep_) {  // se despertó
      asleepMs_ += now - asleepSince_;
      wakes_++;
      lastWakeEpoch_ = time(nullptr);
      notAsleepSince_ = now;
    }
    wasAsleep_ = asleep;

    if (inBedKnown_ && wasInBed_ && !inBed) bedExits_++;
    if (inBed) inBedKnown_ = true;
    wasInBed_ = inBed;

    if (asleep) sample(v, now);

    // Apneas que cuenta el propio radar en su resumen periódico
    if (v.compositeMs && v.compositeMs != lastCompositeMs_) {
      lastCompositeMs_ = v.compositeMs;
      if (v.composite.apnea > lastApnea_) note("apnea detectada por el radar (" + String(v.composite.apnea) + ")");
      lastApnea_ = v.composite.apnea;
      turnovers_ = v.composite.turnovers;
    }

    bool over = !asleep && !night && now - notAsleepSince_ > NIGHT_END_AWAKE_MS;
    if (!over && now - startMs_ > 16UL * 3600000) over = true;  // por si acaso
    if (over) {
      finish(v, now);
      active = false;
      return true;
    }
    return false;
  }

  const String &summary() const { return summary_; }

  // Estado en curso, para la web
  String liveJson(uint32_t now) const {
    if (!active) return "null";
    uint32_t ms = asleepMs_ + (wasAsleep_ ? now - asleepSince_ : 0);
    return "{\"min\":" + String(ms / 60000) + ",\"wakes\":" + String(wakes_) + ",\"notes\":" + String(notes_.size()) + "}";
  }

private:
  uint32_t startMs_ = 0, startEpoch_ = 0, lastWakeEpoch_ = 0;
  uint32_t asleepMs_ = 0, asleepSince_ = 0, notAsleepSince_ = 0;
  bool wasAsleep_ = false, wasInBed_ = false, inBedKnown_ = false;
  int wakes_ = 0, bedExits_ = 0;
  VitalStat breath_, heart_;
  uint32_t lastSample_ = 0, lastVitalMs_ = 0, gapStartEpoch_ = 0;
  bool inGap_ = false;
  uint8_t lastHeart_ = 0, lastBreathState_ = 0;
  uint32_t lastCompositeMs_ = 0;
  uint8_t lastApnea_ = 0, turnovers_ = 0;
  std::vector<String> notes_;
  String summary_;

  static String hm(uint32_t epoch) {
    if (epoch < 1700000000) return "?";
    time_t t = epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    char b[6];
    strftime(b, sizeof(b), "%H:%M", &lt);
    return b;
  }

  static String dur(uint32_t ms) {
    uint32_t m = ms / 60000;
    return m >= 60 ? String(m / 60) + " h " + String(m % 60) + " min" : String(m) + " min";
  }

  void note(const String &what) {
    if (notes_.size() < 8) notes_.push_back(hm(time(nullptr)) + " " + what);
    else if (notes_.size() == 8) notes_.push_back("…y más");
  }

  void start(uint32_t now) {
    *this = SleepNight();
    active = true;
    startMs_ = now;
    notAsleepSince_ = now;
    lastVitalMs_ = now;
  }

  void sample(const RadarValues &v, uint32_t now) {
    bool fresh = (v.heartMs && now - v.heartMs < VITAL_SAMPLE_MS) || (v.breathMs && now - v.breathMs < VITAL_SAMPLE_MS);
    if (fresh) {
      if (inGap_) {
        inGap_ = false;
        note("sin datos de pulso ni respiración desde las " + hm(gapStartEpoch_));
      }
      lastVitalMs_ = now;
    } else if (!inGap_ && now - lastVitalMs_ > VITAL_GAP_MS) {
      inGap_ = true;
      gapStartEpoch_ = time(nullptr) - VITAL_GAP_MS / 1000;
    }

    if (v.breathState != lastBreathState_) {
      if (v.breathState == 2) note("respiración rápida según el radar");
      else if (v.breathState == 3) note("respiración lenta según el radar");
      lastBreathState_ = v.breathState;
    }

    if (now - lastSample_ < VITAL_SAMPLE_MS) return;
    lastSample_ = now;
    if (v.breath && v.breathMs && now - v.breathMs < VITAL_SAMPLE_MS) breath_.add(v.breath);
    if (v.heart && v.heartMs && now - v.heartMs < VITAL_SAMPLE_MS) {
      if (lastHeart_ && abs((int)v.heart - (int)lastHeart_) >= HEART_JUMP)
        note("pulso " + String(v.heart > lastHeart_ ? "subió" : "bajó") + " de " + lastHeart_ + " a " + v.heart);
      lastHeart_ = v.heart;
      heart_.add(v.heart);
    }
  }

  void finish(const RadarValues &v, uint32_t now) {
    if (wasAsleep_) asleepMs_ += now - asleepSince_;
    String s = "Resumen de la noche: dormiste " + dur(asleepMs_) + " (" + hm(startEpoch_) + "–" + hm(lastWakeEpoch_) + ")";
    int realWakes = wakes_ > 0 ? wakes_ - 1 : 0;  // el último despertar es el de la mañana
    s += ", " + String(realWakes) + (realWakes == 1 ? " despertar" : " despertares");
    if (bedExits_) s += ", " + String(bedExits_) + (bedExits_ == 1 ? " vez" : " veces") + " fuera de la cama";
    s += ". Respiración " + breath_.text("/min") + ". Pulso " + heart_.text("/min") + ".";
    if (turnovers_) s += " Vueltas en la cama: " + String(turnovers_) + ".";
    if (v.statsMs && now - v.statsMs < 16UL * 3600000 && v.stats.sleepMin) {
      s += " Según el radar: calidad " + String(v.stats.score) + "/100, profundo " + v.stats.deepPct + " %, ligero " +
           v.stats.lightPct + " %, despierto " + v.stats.wakePct + " %.";
    }
    if (inGap_) note("sin datos de pulso ni respiración desde las " + hm(gapStartEpoch_) + " hasta el final");
    if (notes_.empty()) s += " Sin cambios destacados.";
    else {
      s += " Cambios destacados: ";
      for (size_t i = 0; i < notes_.size(); i++) s += (i ? "; " : "") + notes_[i];
      s += ".";
    }
    summary_ = s;
  }
};

// RadarLink.h — comunicación con el C1001 sin bloquear.
//
// El C1001 manda por su cuenta un aviso cada vez que cambia algo (presencia, movimiento, distancia, sueño...).
// La librería de DFRobot pregunta dato a dato (~550 ms por respuesta) y tira esos avisos. Aquí se leen todas
// las tramas que llegan, tanto avisos como respuestas, y se guardan los últimos valores. Algunos datos se
// siguen preguntando de vez en cuando, por si el radar no los avisa.
//
// Trama: 53 59 | ctrl | cmd | lenH lenL | datos... | suma | 54 43
// (suma = byte bajo de la suma de todo lo anterior). En las respuestas cmd lleva el bit 0x80; en los avisos, no.
//
// Datos que se leen:
//   0x80 01 presencia · 02 movimiento · 03 intensidad · 04 distancia (cm) · 05 posición x/y/z (cm, signo+magnitud)
//   0x81 01 estado de la respiración · 02 respiraciones/min
//   0x85 02 pulso (latidos/min)
//   0x84 01 en la cama · 02 sueño · resumen cada 10 min (8 bytes) · estadísticas de la noche (12 bytes)
//   0x83 01 caída · 05 quieto demasiado tiempo (solo en modo caídas)
//   0x02 08 modo de trabajo (1 caídas, 2 sueño)

#pragma once
#include <Arduino.h>

struct SleepComposite {  // resumen que el radar manda cada ~10 min en modo sueño
  uint8_t presence, sleepState, avgBreath, avgHeart, turnovers, bigMovePct, smallMovePct, apnea;
};

struct SleepStats {  // estadísticas de la noche que calcula el radar (al levantarse)
  uint8_t score;
  uint16_t sleepMin;
  uint8_t wakePct, lightPct, deepPct, outOfBedMin, exits, turnovers, avgBreath, avgHeart, apnea;
};

struct RadarValues {
  volatile uint8_t presence = 0;   // 0 nadie, 1 alguien
  volatile uint8_t movement = 0;   // 0 nada, 1 quieto, 2 activo
  volatile uint8_t moveLevel = 0;  // intensidad del movimiento 0..100
  volatile uint16_t distance = 0;  // cm
  volatile int16_t posX = 0, posY = 0, posZ = 0;  // cm
  volatile uint32_t posMs = 0;     // millis() de la última posición (0 = nunca)
  volatile uint8_t sleep = 3;      // 0 profundo, 1 ligero, 2 despierto, 3 sin datos
  volatile uint8_t inBed = 0;
  volatile uint8_t breath = 0;     // respiraciones por minuto
  volatile uint8_t breathState = 0;  // 1 normal, 2 rápida, 3 lenta, 4 sin detectar
  volatile uint32_t breathMs = 0;
  volatile uint8_t heart = 0;      // latidos por minuto
  volatile uint32_t heartMs = 0;
  volatile uint8_t fall = 0;       // 1 = caída detectada
  volatile uint8_t stillAlarm = 0; // 1 = alguien lleva demasiado tiempo quieto (modo caídas)
  volatile uint8_t workMode = 0;   // 1 caídas, 2 sueño, 0 desconocido
  volatile uint32_t lastFrameMs = 0;
  volatile uint32_t reports = 0;   // avisos espontáneos recibidos
  volatile uint32_t replies = 0;   // respuestas a consultas
  SleepComposite composite = {};
  volatile uint32_t compositeMs = 0;
  SleepStats stats = {};
  volatile uint32_t statsMs = 0;
};

class RadarLink {
public:
  RadarValues v;

  // Se llama por cada cambio de presencia o (sin presencia) de movimiento, para el registro.
  void (*onChange)(const char *what, int value, bool report) = nullptr;

  void begin(HardwareSerial *s) { s_ = s; }

  // Leer todo lo que haya llegado. No bloquea.
  void poll() {
    while (s_ && s_->available()) feed((uint8_t)s_->read());
  }

  // Consulta de un dato (respuesta con cmd | 0x80)
  void query(uint8_t ctrl, uint8_t cmd) {
    uint8_t d = 0x0F;
    send(ctrl, cmd, &d, 1);
  }

  void send(uint8_t ctrl, uint8_t cmd, const uint8_t *data, uint16_t len) {
    uint8_t f[24];
    if (len > sizeof(f) - 9 || !s_) return;
    f[0] = 0x53, f[1] = 0x59, f[2] = ctrl, f[3] = cmd, f[4] = len >> 8, f[5] = len & 0xFF;
    memcpy(f + 6, data, len);
    uint8_t sum = 0;
    for (int i = 0; i < 6 + len; i++) sum += f[i];
    f[6 + len] = sum, f[7 + len] = 0x54, f[8 + len] = 0x43;
    s_->write(f, 9 + len);
  }

  void send1(uint8_t ctrl, uint8_t cmd, uint8_t value) { send(ctrl, cmd, &value, 1); }

  // Al cambiar de modo, los datos del modo anterior dejan de llegar: se borran para no arrastrarlos.
  void clearModeData() {
    v.sleep = 3, v.inBed = 0, v.breath = 0, v.breathState = 0, v.heart = 0;
    v.breathMs = 0, v.heartMs = 0, v.posMs = 0, v.fall = 0, v.stillAlarm = 0;
  }

private:
  HardwareSerial *s_ = nullptr;
  uint8_t buf_[64];
  uint16_t pos_ = 0, need_ = 0;

  static int16_t signMag(uint8_t hi, uint8_t lo) {
    int16_t m = ((hi & 0x7F) << 8) | lo;
    return (hi & 0x80) ? -m : m;
  }

  void feed(uint8_t b) {
    if (pos_ == 0 && b != 0x53) return;
    if (pos_ == 1 && b != 0x59) {
      pos_ = (b == 0x53) ? 1 : 0;
      return;
    }
    buf_[pos_++] = b;
    if (pos_ == 6) {
      uint16_t len = (buf_[4] << 8) | buf_[5];
      if (len > sizeof(buf_) - 9) {  // trama imposible: resincronizar
        pos_ = 0;
        return;
      }
      need_ = 6 + len + 3;
    }
    if (pos_ >= 6 && pos_ == need_) {
      uint16_t len = need_ - 9;
      uint8_t sum = 0;
      for (uint16_t i = 0; i < 6 + len; i++) sum += buf_[i];
      if (sum == buf_[6 + len] && buf_[7 + len] == 0x54 && buf_[8 + len] == 0x43)
        handle(buf_[2], buf_[3], buf_ + 6, len);
      pos_ = 0;
    }
  }

  void handle(uint8_t ctrl, uint8_t cmd, const uint8_t *d, uint16_t len) {
    bool report = !(cmd & 0x80);
    uint8_t c = cmd & 0x7F;
    uint32_t now = millis();
    v.lastFrameMs = now;
    if (report) v.reports++; else v.replies++;
    if (len < 1) return;

    if (ctrl == 0x80) {
      if (c == 0x01) {
        if (d[0] != v.presence && onChange) onChange("presencia", d[0], report);
        v.presence = d[0];
      } else if (c == 0x02) {
        if (d[0] != v.movement && !v.presence && onChange) onChange("movimiento", d[0], report);
        v.movement = d[0];
      } else if (c == 0x03) {
        v.moveLevel = d[0];
      } else if (c == 0x04 && len >= 2) {
        v.distance = (d[0] << 8) | d[1];
      } else if (c == 0x05 && len >= 6) {
        v.posX = signMag(d[0], d[1]), v.posY = signMag(d[2], d[3]), v.posZ = signMag(d[4], d[5]);
        v.posMs = now;
      }
    } else if (ctrl == 0x81) {
      if (c == 0x01) v.breathState = d[0];
      else if (c == 0x02) v.breath = d[0], v.breathMs = now;
    } else if (ctrl == 0x85) {
      if (c == 0x02) v.heart = d[0], v.heartMs = now;
    } else if (ctrl == 0x84) {
      if (c == 0x01) {
        if (d[0] != v.inBed && onChange) onChange("en la cama", d[0], report);
        v.inBed = d[0];
      } else if (c == 0x02) {
        if (d[0] != v.sleep && onChange) onChange("sueño", d[0], report);
        v.sleep = d[0];
      } else if (len == 8) {  // resumen periódico (0x0C/0x8D según el firmware del radar)
        memcpy(&v.composite, d, 8);
        v.compositeMs = now;
      } else if (len >= 12) {  // estadísticas de la noche (0x0D/0x8F)
        SleepStats s;
        s.score = d[0], s.sleepMin = (d[1] << 8) | d[2], s.wakePct = d[3], s.lightPct = d[4], s.deepPct = d[5];
        s.outOfBedMin = d[6], s.exits = d[7], s.turnovers = d[8], s.avgBreath = d[9], s.avgHeart = d[10], s.apnea = d[11];
        v.stats = s;
        v.statsMs = now;
        if (onChange) onChange("estadísticas de sueño", s.score, report);
      }
    } else if (ctrl == 0x83) {
      if (c == 0x01) {
        if (d[0] != v.fall && onChange) onChange("caída", d[0], report);
        v.fall = d[0];
      } else if (c == 0x05) {
        if (d[0] != v.stillAlarm && onChange) onChange("quieto demasiado tiempo", d[0], report);
        v.stillAlarm = d[0];
      }
    } else if (ctrl == 0x02 && c == 0x08) {
      v.workMode = d[0];
    }
  }
};

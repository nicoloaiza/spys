// RadarLink.h — comunicación con el C1001 sin bloquear.
//
// El C1001 manda por su cuenta un aviso cada vez que cambia algo (presencia, movimiento, distancia, sueño...).
// La librería de DFRobot pregunta dato a dato (~550 ms por respuesta) y tira esos avisos. Aquí se leen todas
// las tramas que llegan, tanto avisos como respuestas, y se guardan los últimos valores. Algunos datos se
// siguen preguntando de vez en cuando, por si el radar no los avisa.
//
// Trama: 53 59 | ctrl | cmd | lenH lenL | datos... | suma | 54 43
// (suma = byte bajo de la suma de todo lo anterior). En las respuestas cmd lleva el bit 0x80; en los avisos, no.

#pragma once
#include <Arduino.h>

struct RadarValues {
  volatile uint8_t presence = 0;   // 0 nadie, 1 alguien
  volatile uint8_t movement = 0;   // 0 nada, 1 quieto, 2 activo
  volatile uint8_t moveLevel = 0;  // intensidad del movimiento 0..100
  volatile uint16_t distance = 0;  // cm
  volatile uint8_t sleep = 3;      // 0 profundo, 1 ligero, 2 despierto, 3 sin datos
  volatile uint8_t inBed = 0;
  volatile uint8_t breath = 0;     // respiraciones por minuto
  volatile uint32_t lastFrameMs = 0;
  volatile uint32_t reports = 0;   // avisos espontáneos recibidos
  volatile uint32_t replies = 0;   // respuestas a consultas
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

  void query(uint8_t ctrl, uint8_t cmd) {
    uint8_t f[10] = {0x53, 0x59, ctrl, cmd, 0x00, 0x01, 0x0F, 0, 0x54, 0x43};
    uint8_t sum = 0;
    for (int i = 0; i < 7; i++) sum += f[i];
    f[7] = sum;
    s_->write(f, sizeof(f));
  }

private:
  HardwareSerial *s_ = nullptr;
  uint8_t buf_[64];
  uint16_t pos_ = 0, need_ = 0;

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
    v.lastFrameMs = millis();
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
      }
    } else if (ctrl == 0x84) {
      if (c == 0x01) {
        if (d[0] != v.inBed && onChange) onChange("en la cama", d[0], report);
        v.inBed = d[0];
      } else if (c == 0x02) {
        if (d[0] != v.sleep && onChange) onChange("sueño", d[0], report);
        v.sleep = d[0];
      }
    } else if (ctrl == 0x81) {
      if (c == 0x02) v.breath = d[0];
    }
  }
};

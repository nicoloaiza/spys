// SamsungTv.h — apagar un TV Samsung Tizen (2018+) por la red, con la misma API que usa la app SmartThings.
//
//  - Estado:  GET http://<ip>:8001/api/v2/  -> device.PowerState = "on" | "standby" (si el TV está apagado del
//             todo, no responde).
//  - Mando:   WebSocket seguro wss://<ip>:8002/api/v2/channels/samsung.remote.control?name=<base64>&token=<t>
//             y se envía la tecla KEY_POWER.
//  - La primera vez el TV muestra un aviso "¿Permitir SPYS?". Al aceptarlo con el mando, el TV devuelve
//    un token que guardamos en NVS; a partir de ahí ya no pregunta.
//
// KEY_POWER es un interruptor (enciende o apaga), así que SOLO se envía si el TV dice estar "on".
// Todas las funciones son bloqueantes (hasta ~35 s al emparejar): llamarlas desde una tarea propia.

#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <fcntl.h>

#ifndef TV_LOG
#define TV_LOG(...) Serial.printf(__VA_ARGS__)
#endif

class SamsungTv {
public:
  enum Power { UNREACHABLE, STANDBY, ON };
  enum OffResult { OFF_SENT, ALREADY_OFF, NOT_PAIRED, OFF_FAILED, STILL_ON };

  SamsungTv(const char *label, const char *nvsKey) : label_(label), key_(nvsKey) {}

  void setIp(const String &ip) { ip_ = ip; }
  const String &ip() const { return ip_; }

  void begin() {
    Preferences p;
    p.begin("samsungtv", true);
    token_ = p.getString(key_, "");
    p.end();
  }

  const char *label() const { return label_; }
  bool paired() const { return token_.length() > 0; }

  Power power() {
    if (!ip_.length()) return UNREACHABLE;
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(2000);
    http.setTimeout(3000);
    String url = String("http://") + ip_ + ":8001/api/v2/";
    if (!http.begin(url)) return UNREACHABLE;
    int code = http.GET();
    if (code != 200) {
      http.end();
      return UNREACHABLE;
    }
    String body = http.getString();
    http.end();
    if (body.indexOf("\"PowerState\":\"on\"") >= 0) return ON;
    if (body.indexOf("\"PowerState\"") >= 0) return STANDBY;  // cualquier otro valor: "standby", etc.
    return ON;  // modelos sin PowerState: si responde, está encendido
  }

  // Abre la sesión del mando a distancia. Si no hay token, el TV muestra el aviso y esperamos hasta 35 s a que se
  // acepte. Devuelve true si quedó autorizado (y guarda el token nuevo).
  bool pair() {
    WiFiClientSecure c;
    bool ok = openSession(c, 35000);
    c.stop();
    return ok;
  }

  // Apaga el TV si está encendido.
  OffResult turnOff() {
    Power p = power();
    if (p != ON) {
      TV_LOG("[tv] %s: %s, no hace falta apagarlo.\r\n", label_, p == STANDBY ? "en standby" : "no responde (apagado)");
      return ALREADY_OFF;
    }
    if (!paired()) {
      TV_LOG("[tv] %s: está encendido pero SPYS no está autorizado todavía; no se puede apagar.\r\n", label_);
      return NOT_PAIRED;
    }
    // KEY_POWER a veces no hace efecto (el TV lo acepta pero sigue encendido). Se comprueba y se reintenta.
    for (int attempt = 1; attempt <= 3; attempt++) {
      if (!sendPower()) {
        if (attempt == 3) return OFF_FAILED;
        delay(3000);
        continue;
      }
      // Esperar hasta 20 s a que deje de decir "on"
      uint32_t until = millis() + 20000;
      while (millis() < until) {
        delay(2000);
        Power q = power();
        if (q != ON) {
          TV_LOG("[tv] %s: apagado comprobado (%s) tras el intento %d.\r\n", label_,
                 q == STANDBY ? "standby" : "ya no responde", attempt);
          return OFF_SENT;
        }
      }
      TV_LOG("[tv] %s: sigue encendido 20 s después del intento %d.\r\n", label_, attempt);
    }
    return STILL_ON;
  }

  bool sendPower() {
    WiFiClientSecure c;
    if (!openSession(c, 8000)) {
      c.stop();
      return false;
    }
    const char *msg =
        "{\"method\":\"ms.remote.control\",\"params\":{\"Cmd\":\"Click\",\"DataOfCmd\":\"KEY_POWER\","
        "\"Option\":\"false\",\"TypeOfRemote\":\"SendRemoteKey\"}}";
    bool sent = sendText(c, msg);
    delay(500);
    c.stop();
    TV_LOG("[tv] %s: KEY_POWER %s.\r\n", label_, sent ? "enviado" : "no se pudo enviar");
    return sent;
  }

private:
  const char *label_, *key_;
  String ip_;
  String token_;

  void saveToken(const String &t) {
    token_ = t;
    Preferences p;
    p.begin("samsungtv", false);
    p.putString(key_, t);
    p.end();
  }

  bool openSession(WiFiClientSecure &c, uint32_t waitMs) {
    c.setInsecure();            // el TV usa un certificado autofirmado
    c.setHandshakeTimeout(10);  // segundos (por defecto 120)
    c.setTimeout(5000);         // milisegundos para lecturas
    TV_LOG("[tv] %s: conectando a %s:8002...\r\n", label_, ip_.c_str());
    uint32_t t0 = millis();
    if (!ip_.length() || !c.connect(ip_.c_str(), 8002, 5000)) {
      TV_LOG("[tv] %s: no se pudo conectar al puerto 8002.\r\n", label_);
      return false;
    }
    String path = "/api/v2/channels/samsung.remote.control?name=U1BZUw==";  // "SPYS"
    if (token_.length()) path += "&token=" + token_;
    c.printf("GET %s HTTP/1.1\r\nHost: %s:8002\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n",
             path.c_str(), ip_.c_str());
    if (!paired()) TV_LOG("[tv] %s: acepta el aviso \"SPYS\" en la pantalla del TV...\r\n", label_);

    // Algunos modelos no contestan al WebSocket hasta que se acepta el aviso: esperar todo el margen.
    uint32_t deadline = millis() + waitMs;
    while (!c.available() && c.connected() && millis() < deadline) delay(50);
    // Socket no bloqueante: si no, available()/read() se quedan esperando para siempre cuando el TV no contesta
    // (por ejemplo mientras muestra el aviso de permiso) y los límites de tiempo de abajo no sirven.
    int fd = c.fd();
    if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    TV_LOG("[tv] %s: conexión segura en %lu ms, esperando respuesta del TV...\r\n", label_, (unsigned long)(millis() - t0));
    String status = c.readStringUntil('\n');
    if (status.indexOf(" 101") < 0) {
      TV_LOG("[tv] %s: el TV rechazó el WebSocket (%s).\r\n", label_, status.c_str());
      return false;
    }
    for (;;) {  // saltar cabeceras
      String h = c.readStringUntil('\n');
      if (h.length() <= 1) break;
    }

    String msg;
    while (millis() < deadline) {
      if (!readText(c, msg, deadline)) break;
      if (msg.indexOf("ms.channel.connect") >= 0) {
        int i = msg.indexOf("\"token\":\"");
        if (i >= 0) {
          i += 9;
          String t = msg.substring(i, msg.indexOf('"', i));
          if (t.length() && t != token_) {
            saveToken(t);
            TV_LOG("[tv] %s: autorizado, token guardado.\r\n", label_);
          }
        }
        return true;
      }
      if (msg.indexOf("ms.channel.unauthorized") >= 0) {
        TV_LOG("[tv] %s: el TV denegó el acceso. Si lo rechazaste, desbloquéalo en Ajustes > General > "
                      "Administrador de dispositivos externos > Administrador de conexión de dispositivos.\r\n", label_);
        if (token_.length()) saveToken("");  // el token ya no vale
        return false;
      }
    }
    TV_LOG("[tv] %s: sin respuesta del TV (¿no se aceptó el aviso a tiempo?).\r\n", label_);
    return false;
  }

  // Lee una trama de texto del servidor (sin máscara). Ignora ping/pong.
  static bool readText(WiFiClientSecure &c, String &out, uint32_t deadline) {
    while (millis() < deadline) {
      if (!c.connected()) return false;
      if (c.available() < 2) {
        delay(20);
        continue;
      }
      uint8_t h[2];
      if (c.readBytes(h, 2) != 2) return false;
      uint8_t op = h[0] & 0x0F;
      uint64_t len = h[1] & 0x7F;
      if (len == 126) {
        uint8_t e[2];
        if (c.readBytes(e, 2) != 2) return false;
        len = (e[0] << 8) | e[1];
      } else if (len == 127) {
        uint8_t e[8];
        if (c.readBytes(e, 8) != 8) return false;
        len = 0;
        for (int i = 0; i < 8; i++) len = (len << 8) | e[i];
      }
      if (len > 8192) return false;
      String payload;
      payload.reserve(len);
      for (uint64_t i = 0; i < len; i++) {
        int b = -1;
        uint32_t t = millis();
        while ((b = c.read()) < 0) {
          if (millis() - t > 3000) return false;
          delay(1);
        }
        payload += (char)b;
      }
      if (op == 0x1) {
        out = payload;
        return true;
      }
      if (op == 0x8) return false;  // close
    }
    return false;
  }

  // Envía una trama de texto con máscara (obligatoria del cliente al servidor).
  static bool sendText(WiFiClientSecure &c, const char *text) {
    size_t n = strlen(text);
    uint8_t hdr[8];
    size_t h = 0;
    hdr[h++] = 0x81;
    if (n < 126) {
      hdr[h++] = 0x80 | n;
    } else {
      hdr[h++] = 0x80 | 126;
      hdr[h++] = n >> 8;
      hdr[h++] = n & 0xFF;
    }
    uint8_t mask[4];
    for (auto &m : mask) m = esp_random() & 0xFF;
    memcpy(hdr + h, mask, 4);
    h += 4;
    if (c.write(hdr, h) != h) return false;
    uint8_t buf[64];
    for (size_t i = 0; i < n; i += sizeof(buf)) {
      size_t k = min(sizeof(buf), n - i);
      for (size_t j = 0; j < k; j++) buf[j] = text[i + j] ^ mask[(i + j) % 4];
      if (c.write(buf, k) != k) return false;
    }
    return true;
  }
};

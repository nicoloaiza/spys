// Config.h — ajustes que se cambian desde la página web y se guardan en NVS (sobreviven a reinicios y OTA).

#pragma once
#include <Arduino.h>
#include <Preferences.h>

// Eventos que pueden avisar a un webhook (URL configurable para cada uno; vacía = no se avisa)
static const char *HOOK_EVENTS[] = {"entrar", "salir", "dormir", "despertar", "acostarse", "levantarse", "caida", "resumen"};
static const int HOOK_COUNT = sizeof(HOOK_EVENTS) / sizeof(HOOK_EVENTS[0]);

static int hookIndex(const String &ev) {
  for (int i = 0; i < HOOK_COUNT; i++)
    if (ev == HOOK_EVENTS[i]) return i;
  return -1;
}

struct Config {
  bool tvEnabled = true;            // apagar el TV al dormirse de noche
  String tvIp = "192.168.1.16";     // TV Recámara
  int nightStart = 23 * 60 + 59;    // minutos desde medianoche (23:59)
  int nightEnd = 7 * 60;            // 07:00. Si inicio == fin, cuenta como "todo el día"
  String password;                  // vacío = la web no pide contraseña
  // Modo caídas de día (fuera del horario nocturno); de noche, modo sueño
  bool fallEnabled = false;         // con el radar en la pared, el modo caídas no detecta bien las salidas
  int installHeight = 120;          // cm del radar sobre el suelo
  int fallSens = 2;                 // sensibilidad 0..3
  // Zona de la cama (posición que da el radar en modo sueño)
  bool bedSet = false;
  int bedX = 0, bedY = 0, bedR = 60;  // cm
  // Webhooks
  String hooks[8];
  bool hookJson = true;             // cuerpo JSON (IFTTT, Home Assistant...) o texto plano (ntfy...)

  void load() {
    Preferences p;
    p.begin("config", true);
    tvEnabled = p.getBool("tvOn", tvEnabled);
    tvIp = p.getString("tvIp", tvIp);
    nightStart = p.getInt("nStart", nightStart);
    nightEnd = p.getInt("nEnd", nightEnd);
    password = p.getString("pass", password);
    fallEnabled = p.getBool("fallOn", fallEnabled);
    installHeight = p.getInt("instH", installHeight);
    fallSens = p.getInt("fallS", fallSens);
    bedSet = p.getBool("bedSet", bedSet);
    bedX = p.getInt("bedX", bedX);
    bedY = p.getInt("bedY", bedY);
    bedR = p.getInt("bedR", bedR);
    hookJson = p.getBool("hookJson", hookJson);
    for (int i = 0; i < HOOK_COUNT; i++) hooks[i] = p.getString((String("h_") + HOOK_EVENTS[i]).c_str(), "");
    p.end();
  }

  void save() const {
    Preferences p;
    p.begin("config", false);
    p.putBool("tvOn", tvEnabled);
    p.putString("tvIp", tvIp);
    p.putInt("nStart", nightStart);
    p.putInt("nEnd", nightEnd);
    p.putString("pass", password);
    p.putBool("fallOn", fallEnabled);
    p.putInt("instH", installHeight);
    p.putInt("fallS", fallSens);
    p.putBool("bedSet", bedSet);
    p.putInt("bedX", bedX);
    p.putInt("bedY", bedY);
    p.putInt("bedR", bedR);
    p.putBool("hookJson", hookJson);
    for (int i = 0; i < HOOK_COUNT; i++) p.putString((String("h_") + HOOK_EVENTS[i]).c_str(), hooks[i]);
    p.end();
  }
};

static String hhmm(int minutes) {
  char b[6];
  snprintf(b, sizeof(b), "%02d:%02d", minutes / 60, minutes % 60);
  return b;
}

// "23:59" -> 1439; -1 si el formato no es válido
static int parseHhmm(const String &s) {
  int c = s.indexOf(':');
  if (c < 1) return -1;
  int h = s.substring(0, c).toInt(), m = s.substring(c + 1).toInt();
  if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

static bool validIp(const String &s) {
  IPAddress a;
  return a.fromString(s);
}

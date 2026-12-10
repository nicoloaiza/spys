// Config.h — ajustes que se cambian desde la página web y se guardan en NVS (sobreviven a reinicios y OTA).

#pragma once
#include <Arduino.h>
#include <Preferences.h>

struct Config {
  bool tvEnabled = true;            // apagar el TV al dormirse de noche
  String tvIp = "192.168.1.16";     // TV Recámara
  int nightStart = 23 * 60 + 59;    // minutos desde medianoche (23:59)
  int nightEnd = 7 * 60;            // 07:00. Si inicio == fin, cuenta como "todo el día"
  String password;                  // vacío = la web no pide contraseña

  void load() {
    Preferences p;
    p.begin("config", true);
    tvEnabled = p.getBool("tvOn", tvEnabled);
    tvIp = p.getString("tvIp", tvIp);
    nightStart = p.getInt("nStart", nightStart);
    nightEnd = p.getInt("nEnd", nightEnd);
    password = p.getString("pass", password);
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

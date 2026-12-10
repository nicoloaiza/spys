// EventLog.h — historial de eventos de las últimas 24 horas, guardado en la flash (LittleFS) para que
// sobreviva a reinicios, cortes de luz y actualizaciones.
//
// Formato del archivo /events.txt: una línea por evento "epoch<TAB>categoría<TAB>texto".
// Categorías: "hab" (habitación: entrar, salir, dormir, despertar), "tv", "sis" (sistema).
//
// Los eventos que ocurren antes de tener hora (justo tras arrancar) se guardan en memoria y se escriben
// en cuanto se sincroniza la hora, con su hora real calculada a partir de millis().

#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <time.h>
#include <vector>

static const uint32_t EVENT_WINDOW_S = 24 * 3600;
static const size_t EVENT_FILE_MAX = 96 * 1024;  // por si hubiera una avalancha de eventos
static const char *EVENT_FILE = "/events.txt";

struct PendingEvent {
  uint32_t ms;
  String cat, text;
};

static bool g_evFsOk = false;
static SemaphoreHandle_t g_evMutex = nullptr;
static std::vector<PendingEvent> g_evPending;
static uint32_t g_evSeq = 0;  // cambia con cada evento nuevo (para que la web sepa si refrescar)

static bool evTimeValid() { return time(nullptr) > 1700000000; }

static void evAppendLine(uint32_t epoch, const String &cat, const String &text) {
  File f = LittleFS.open(EVENT_FILE, FILE_APPEND);
  if (!f) return;
  String clean = text;
  clean.replace("\t", " ");
  clean.replace("\n", " ");
  f.printf("%lu\t%s\t%s\n", (unsigned long)epoch, cat.c_str(), clean.c_str());
  f.close();
}

// Reescribe el archivo quedándose solo con las últimas 24 h.
static void evPruneLocked() {
  if (!g_evFsOk || !evTimeValid()) return;
  uint32_t cutoff = time(nullptr) - EVENT_WINDOW_S;
  File in = LittleFS.open(EVENT_FILE, FILE_READ);
  if (!in) return;
  String keep;
  keep.reserve(in.size());
  while (in.available()) {
    String line = in.readStringUntil('\n');
    if ((uint32_t)line.toInt() >= cutoff) keep += line + "\n";
  }
  in.close();
  while (keep.length() > EVENT_FILE_MAX) keep = keep.substring(keep.indexOf('\n') + 1);  // descarta los más viejos
  File out = LittleFS.open(EVENT_FILE, FILE_WRITE);
  if (out) {
    out.print(keep);
    out.close();
  }
}

static void eventLogBegin() {
  g_evMutex = xSemaphoreCreateMutex();
  g_evFsOk = LittleFS.begin(true, "/fs", 4, "spiffs");  // formatea la partición la primera vez
}

// Registra un evento. Se puede llamar desde cualquier tarea.
static void eventAdd(const char *cat, const String &text) {
  if (!g_evMutex) return;
  xSemaphoreTake(g_evMutex, portMAX_DELAY);
  if (g_evFsOk && evTimeValid()) {
    evAppendLine(time(nullptr), cat, text);
  } else if (g_evPending.size() < 30) {
    g_evPending.push_back({millis(), cat, text});
  }
  g_evSeq++;
  xSemaphoreGive(g_evMutex);
}

// Llamar periódicamente (p. ej. cada segundo): vuelca los eventos pendientes cuando ya hay hora
// y poda el archivo una vez por hora.
static void eventLogTick() {
  static uint32_t lastPrune = 0;
  static bool prunedOnce = false;
  if (!g_evMutex || !g_evFsOk || !evTimeValid()) return;
  xSemaphoreTake(g_evMutex, portMAX_DELAY);
  if (!g_evPending.empty()) {
    uint32_t nowEpoch = time(nullptr), nowMs = millis();
    for (auto &e : g_evPending) evAppendLine(nowEpoch - (nowMs - e.ms) / 1000, e.cat, e.text);
    g_evPending.clear();
    g_evSeq++;
  }
  if (!prunedOnce || millis() - lastPrune > 3600UL * 1000) {
    prunedOnce = true;
    lastPrune = millis();
    evPruneLocked();
  }
  xSemaphoreGive(g_evMutex);
}

// JSON con los eventos de las últimas 24 h, del más reciente al más antiguo:
// {"seq":N,"events":[{"t":epoch,"c":"hab","m":"..."}, ...]}
static String eventsJson() {
  String out = "{\"seq\":" + String(g_evSeq) + ",\"events\":[";
  if (!g_evMutex) return out + "]}";
  xSemaphoreTake(g_evMutex, portMAX_DELAY);
  std::vector<String> items;
  uint32_t cutoff = evTimeValid() ? time(nullptr) - EVENT_WINDOW_S : 0;
  if (g_evFsOk) {
    File in = LittleFS.open(EVENT_FILE, FILE_READ);
    while (in && in.available()) {
      String line = in.readStringUntil('\n');
      int a = line.indexOf('\t'), b = line.indexOf('\t', a + 1);
      if (a < 0 || b < 0) continue;
      uint32_t t = line.toInt();
      if (t < cutoff) continue;
      String msg;
      for (char ch : line.substring(b + 1)) {
        if (ch == '"' || ch == '\\') msg += '\\';
        if ((uint8_t)ch >= 0x20) msg += ch;
      }
      items.push_back("{\"t\":" + String(t) + ",\"c\":\"" + line.substring(a + 1, b) + "\",\"m\":\"" + msg + "\"}");
    }
    if (in) in.close();
  }
  for (auto &e : g_evPending) {  // aún sin hora: se marcan con t=0
    String msg = e.text;
    msg.replace("\"", "'");
    items.push_back("{\"t\":0,\"c\":\"" + e.cat + "\",\"m\":\"" + msg + "\"}");
  }
  xSemaphoreGive(g_evMutex);
  for (int i = (int)items.size() - 1; i >= 0; i--) {
    out += items[i];
    if (i) out += ",";
  }
  return out + "]}";
}

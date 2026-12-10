// AppLog.h — registro de eventos: va al puerto serie y se guarda en memoria (últimas LOG_LINES líneas)
// para mostrarlo en la página web cuando SPYS no está conectado por USB.

#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include <time.h>

static const int LOG_LINES = 80;

static String g_logLines[LOG_LINES];
static uint32_t g_logSeq = 0;  // número de la última línea escrita (la primera es la 1)
static SemaphoreHandle_t g_logMutex = nullptr;

static bool timeValid() { return time(nullptr) > 1700000000; }

static String clockText(const char *fmt = "%d/%m %H:%M") {
  if (!timeValid()) return "sin hora";
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  char b[24];
  strftime(b, sizeof(b), fmt, &lt);
  return b;
}

static void logInit() { g_logMutex = xSemaphoreCreateMutex(); }

static void logf(const char *fmt, ...) {
  char msg[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  size_t n = strlen(msg);
  while (n && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) msg[--n] = 0;

  Serial.printf("%s\r\n", msg);

  String stamp = timeValid() ? clockText("%H:%M:%S") : ("+" + String(millis() / 1000) + "s");
  if (g_logMutex) xSemaphoreTake(g_logMutex, portMAX_DELAY);
  g_logSeq++;
  g_logLines[g_logSeq % LOG_LINES] = stamp + " " + msg;
  if (g_logMutex) xSemaphoreGive(g_logMutex);
}

// Devuelve en JSON las líneas posteriores a `since`: {"seq":N,"lines":["...",...]}
static String logJson(uint32_t since) {
  String out = "{\"seq\":";
  if (g_logMutex) xSemaphoreTake(g_logMutex, portMAX_DELAY);
  uint32_t last = g_logSeq;
  uint32_t first = since + 1;
  if (last >= LOG_LINES && first <= last - LOG_LINES) first = last - LOG_LINES + 1;
  if (first < 1) first = 1;
  out += String(last) + ",\"lines\":[";
  for (uint32_t i = first; i <= last; i++) {
    if (i != first) out += ",";
    out += "\"";
    for (char ch : g_logLines[i % LOG_LINES]) {
      if (ch == '"' || ch == '\\') out += '\\';
      if ((uint8_t)ch >= 0x20) out += ch;
    }
    out += "\"";
  }
  if (g_logMutex) xSemaphoreGive(g_logMutex);
  out += "]}";
  return out;
}

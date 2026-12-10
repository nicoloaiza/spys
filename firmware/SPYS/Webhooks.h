// Webhooks.h — avisa a otros servicios (IFTTT, Home Assistant, Node-RED, ntfy...) cuando pasa algo.
//
// Cada evento tiene su propia URL en los ajustes (vacía = no se avisa). Se hace un POST:
//   - JSON:  {"evento":"dormir","texto":"Se durmió","hora":"2026-12-10 23:41","value1":texto,"value2":evento,"value3":hora}
//            (value1..3 son los campos que entiende IFTTT "Webhooks")
//   - texto: el texto del evento tal cual (para ntfy y similares)
// En la URL se pueden usar {evento} y {texto}, que se sustituyen (codificados) antes de llamar.
// Admite http y https (sin comprobar el certificado). Los avisos van por una cola y una tarea propia para no
// frenar ni al radar ni al TV.

#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "Config.h"
#include "AppLog.h"
#include "EventLog.h"

extern Config cfg;

struct HookMsg {
  int8_t idx;
  char text[480];
  uint32_t epoch;
};

static QueueHandle_t g_hookQueue = nullptr;

static String urlEncode(const String &s) {
  String o;
  const char *hex = "0123456789ABCDEF";
  for (uint8_t c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else {
      o += '%';
      o += hex[c >> 4];
      o += hex[c & 15];
    }
  }
  return o;
}

static String jsonEsc(const String &s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

// Encola un aviso. Se puede llamar desde cualquier tarea; si no hay URL para ese evento, no hace nada.
static void hookFire(const char *event, const String &text) {
  int i = hookIndex(event);
  if (i < 0 || !g_hookQueue || !cfg.hooks[i].length()) return;
  HookMsg m;
  m.idx = i;
  strlcpy(m.text, text.c_str(), sizeof(m.text));
  m.epoch = time(nullptr);
  if (xQueueSend(g_hookQueue, &m, 0) != pdTRUE) logf("[webhook] cola llena, se pierde el aviso de %s", event);
}

static int hookSend(const HookMsg &m) {
  String ev = HOOK_EVENTS[m.idx], text = m.text, url = cfg.hooks[m.idx];
  char when[20] = "";
  if (m.epoch > 1700000000) {
    time_t t = m.epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M", &lt);
  }
  url.replace("{evento}", urlEncode(ev));
  url.replace("{texto}", urlEncode(text));

  HTTPClient http;
  WiFiClientSecure tls;
  WiFiClient plain;
  http.setConnectTimeout(5000);
  http.setTimeout(8000);
  bool ok;
  if (url.startsWith("https://")) {
    tls.setInsecure();
    tls.setHandshakeTimeout(10);
    ok = http.begin(tls, url);
  } else {
    ok = http.begin(plain, url);
  }
  if (!ok) return -1;
  int code;
  if (cfg.hookJson) {
    http.addHeader("Content-Type", "application/json");
    String body = "{\"evento\":\"" + ev + "\",\"texto\":\"" + jsonEsc(text) + "\",\"hora\":\"" + when +
                  "\",\"dispositivo\":\"SPYS\",\"value1\":\"" + jsonEsc(text) + "\",\"value2\":\"" + ev + "\",\"value3\":\"" +
                  when + "\"}";
    code = http.POST(body);
  } else {
    http.addHeader("Content-Type", "text/plain; charset=utf-8");
    http.addHeader("Title", "SPYS");
    code = http.POST(text);
  }
  http.end();
  return code;
}

static void hookTask(void *) {
  HookMsg m;
  for (;;) {
    if (xQueueReceive(g_hookQueue, &m, portMAX_DELAY) != pdTRUE) continue;
    int code = hookSend(m);
    if (code < 200 || code >= 300) {  // un reintento a los 10 s
      logf("[webhook] %s: respuesta %d, reintento en 10 s", HOOK_EVENTS[m.idx], code);
      vTaskDelay(pdMS_TO_TICKS(10000));
      code = hookSend(m);
    }
    if (code >= 200 && code < 300) logf("[webhook] %s enviado (%d)", HOOK_EVENTS[m.idx], code);
    else {
      logf("[webhook] %s: falló (%d)", HOOK_EVENTS[m.idx], code);
      eventAdd("sis", String("Webhook \"") + HOOK_EVENTS[m.idx] + "\" falló (" + code + ")");
    }
  }
}

static void hooksBegin() {
  g_hookQueue = xQueueCreate(10, sizeof(HookMsg));
  xTaskCreatePinnedToCore(hookTask, "hooks", 8192, nullptr, 1, nullptr, 1);
}

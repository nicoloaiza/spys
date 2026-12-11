// SPYS — sensor de presencia y sueño: XIAO ESP32-S3 + DFRobot C1001 (60 GHz, modo sueño) como accesorio Matter para HomeKit.
//
// Expone en HomeKit:
//   - "Habitación" (ocupación): hay alguien y está despierto  -> encender luces
//   - "Dormido"    (ocupación): hay alguien dormido (estable) -> escena "Dormir"
//   - "En la cama" (ocupación): alguien acostado (dato del radar o zona de la cama)
//   - "Caída"      (contacto):  se "abre" cuando el radar detecta una caída (de día, en modo caídas)
//
// Modos del radar: de día (fuera del horario nocturno) modo CAÍDAS; de noche modo SUEÑO (pulso, respiración,
// sueño, posición). Al terminar la noche escribe un resumen (SleepNight.h). Webhooks configurables (Webhooks.h).
//
// Además, si detecta que estás dormido dentro del horario configurado, apaga el TV Samsung de la habitación
// por la red (ver SamsungTv.h). Las luces se apagan desde una automatización de HomeKit con el sensor "Dormido".
//
// Página web en http://<ip-de-SPYS>/ : estado, lecturas, simulación de eventos, ajustes del TV y horario,
// registro y actualización de firmware por Wi-Fi.
//
// Wi-Fi: se configura desde el iPhone durante el emparejamiento (Matter por BLE). No hay SSID en el código.
//
// Conexiones C1001 -> XIAO:  VIN->5V  GND->GND  TX->D3 (RX)  RX->D2 (TX)
// (No usar D6/D7: D6 = GPIO43 es la consola UART0 del ESP32-S3 y los logs de arranque se le cuelan al radar.)
//
// Botón BOOT mantenido >5 s: desvincula el accesorio de HomeKit (para volver a emparejarlo).

#include <Arduino.h>
#include <Matter.h>
#include <DFRobot_HumanDetection.h>
#include <WebServer.h>
#include <Update.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <time.h>

#include "AppLog.h"
#define TV_LOG(...) logf(__VA_ARGS__)
#include "SamsungTv.h"
#include "Config.h"
#include "EventLog.h"
#include "RadarLink.h"
#include "SleepNight.h"
#include "Webhooks.h"
#include "WebPage.h"

static const char *FW_VERSION = __DATE__ " " __TIME__;
static const char *DEVICE_NAME = "SPYS";  // nombre en HomeKit/Matter, en la red (DHCP), en el TV y en la web

// ---- Ajustes fijos ----
static const uint32_t EMPTY_HOLD_MS = 30000;      // margen antes de marcar la habitación vacía
static const uint32_t SLEEP_CONFIRM_MS = 180000;  // 3 min en sueño para pasar a "dormido"
static const uint32_t WAKE_CONFIRM_MS = 60000;    // 1 min despierto para pasar a "despierto"
static const uint32_t POLL_MS = 1000;
// Reglas para no confundir "quieto/dormido" con "se fue" (el radar a veces pierde a una persona quieta):
static const uint8_t ACTIVE_LEVEL = 15;              // intensidad de movimiento (0..100) que cuenta como "moverse de verdad"
static const uint32_t MOVE_BEFORE_EXIT_MS = 45000;   // para dar por salida, tiene que haber habido movimiento en los 45 s previos
static const uint32_t STILL_MAX_MS = 3UL * 3600000;  // si el radar no te ve en 3 h, se da por vacía aunque no te viera salir
static const uint32_t QUIET_SLEEP_MS = 10UL * 60000; // de noche, 10 min sin moverse = dormido
static const uint8_t WAKE_ACTIVE_SECS = 20;          // dormido -> despierto: 20 s con movimiento en el último minuto
static const char *TIMEZONE = "<-05>5";           // Bogotá / Lima, UTC-5 sin horario de verano
static const uint32_t BED_DEBOUNCE_MS = 20000;       // acostarse/levantarse: 20 s estable
static const uint32_t POS_FRESH_MS = 10000;          // una posición vale 10 s
static const uint32_t BED_MARK_MS = 20000;           // duración de "marcar la cama"
static const uint8_t MODE_FALL = 1, MODE_SLEEP = 2;

// ---- Objetos ----
DFRobot_HumanDetection radar(&Serial1);  // solo para arrancar el radar y ponerlo en modo sueño
RadarLink radarLink;                          // lectura de avisos sin bloquear
MatterOccupancySensor roomSensor;   // "Habitación"
MatterOccupancySensor sleepSensor;  // "Dormido"
MatterOccupancySensor bedSensor;    // "En la cama"
MatterContactSensor fallSensor;     // "Caída" (cerrado = normal, abierto = caída)
MatterButton button;
SamsungTv tvRecamara("TV Recamara", "recamara_spys");  // clave NVS del token (el de "XiaoPresencia" no vale para SPYS)
WebServer web(80);
Config cfg;

enum State { EMPTY, AWAKE, ASLEEP };
static volatile State state = EMPTY;
static volatile bool radarOk = false;
static volatile uint8_t radarMode = 0;          // MODE_FALL / MODE_SLEEP (0 = aún sin configurar)
static volatile bool radarSwitching = false;    // cambiando de modo (~25 s sin datos)
static volatile bool radarReconfig = false;     // ajustes de caídas cambiados: volver a aplicarlos
static volatile bool bedMarkRequested = false;  // web: "marcar la cama"
static volatile bool inBedNow = false, inZoneNow = false;
static SleepNight night;

// Simulación desde la web: mientras dure, el radar no cambia el estado.
static volatile uint32_t simUntil = 0;     // millis() en que termina; 0 = sin simulación
static volatile bool simNight = false;     // tratar como si fuera de noche durante la simulación
static bool simActive() { return simUntil && (int32_t)(simUntil - millis()) > 0; }

// Órdenes para la tarea del TV (las operaciones con el TV bloquean varios segundos)
static volatile bool tvOffRequested = false, tvPairRequested = false, tvCheckRequested = false;

// Últimas lecturas del radar (para la web)
struct Raw { uint16_t presencia, movimiento, rango, distancia, sueno, enCama, resp; };
static Raw lastRaw = {};

static const char *stateName(State s) {
  return s == EMPTY ? "VACIA" : s == AWAKE ? "DESPIERTO" : "DORMIDO";
}

static void publish(State prev, State s, const char *why) {
  roomSensor.setOccupancy(s == AWAKE);
  sleepSensor.setOccupancy(s == ASLEEP);
  logf("[estado] %s%s", stateName(s), why);

  String ev;
  const char *hook;
  if (s == AWAKE) {
    ev = prev == ASLEEP ? "Se despertó" : "Entró en la habitación";
    hook = prev == ASLEEP ? "despertar" : "entrar";
  } else if (s == ASLEEP) {
    ev = "Se durmió";
    hook = "dormir";
  } else {
    ev = prev == ASLEEP ? "Salió de la habitación (estaba dormido)" : "Salió de la habitación";
    hook = "salir";
  }
  if (*why) ev += " (simulado)";
  eventAdd("hab", ev);
  hookFire(hook, ev);
}

// Texto del resultado de apagar el TV para el historial de eventos
static String offText(SamsungTv::OffResult r) {
  switch (r) {
    case SamsungTv::OFF_SENT: return "TV apagado";
    case SamsungTv::ALREADY_OFF: return "el TV ya estaba apagado";
    case SamsungTv::NOT_PAIRED: return "no se pudo apagar el TV: SPYS no está autorizado";
    case SamsungTv::STILL_ON: return "no se pudo apagar el TV: aceptó la orden 3 veces pero siguió encendido";
    default: return "no se pudo apagar el TV: no respondió";
  }
}

// ---- Hora y franja nocturna ----
static int minutesNow() {
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  return lt.tm_hour * 60 + lt.tm_min;
}

static bool isNight() {
  if (simActive() && simNight) return true;
  if (!timeValid()) return false;  // sin hora fiable no apagamos nada
  int a = cfg.nightStart, b = cfg.nightEnd, m = minutesNow();
  if (a == b) return true;  // todo el día
  return a > b ? (m >= a || m < b) : (m >= a && m < b);
}

// ---- Radar ----
// Busca en qué pines está el radar: envía la consulta de producto del C1001 por cada pareja {RX, TX}
// y se queda con la que contesta con una trama válida (53 59 ...). Devuelve el índice o -1.
static const int PIN_PAIRS[][2] = {{D3, D2}, {D2, D3}};
static int detectRadarPins() {
  const uint8_t q[] = {0x53, 0x59, 0x01, 0x83, 0x00, 0x01, 0x0F, 0x40, 0x54, 0x43};
  for (int i = 0; i < 2; i++) {
    Serial1.end();
    Serial1.begin(115200, SERIAL_8N1, PIN_PAIRS[i][0], PIN_PAIRS[i][1]);
    vTaskDelay(pdMS_TO_TICKS(50));
    while (Serial1.available()) Serial1.read();
    Serial1.write(q, sizeof(q));
    uint32_t t = millis();
    int prev = -1;
    while (millis() - t < 1000) {
      if (Serial1.available()) {
        int b = Serial1.read();
        if (prev == 0x53 && b == 0x59) return i;
        prev = b;
      } else {
        vTaskDelay(1);
      }
    }
  }
  return -1;
}

// Pone el radar en el modo pedido (con la librería: bloquea ~25 s) y activa sus funciones.
// Tras cambiar de modo hay que reiniciar el módulo (como en el ejemplo oficial) o no informa bien.
static bool applyRadarMode(uint8_t mode) {
  radarSwitching = true;
  const char *name = mode == MODE_SLEEP ? "sueño" : "caídas";
  logf("[radar] cambiando a modo %s (unos 25 s sin datos)...", name);
  bool ok = radar.configWorkMode(mode == MODE_SLEEP ? radar.eSleepMode : radar.eFallingMode) == 0;
  if (!ok) logf("[radar] no confirmó el cambio de modo.");
  if (radar.sensorRet() != 0) logf("[radar] el reinicio del módulo no respondió.");
  uint8_t got = radar.getWorkMode();
  ok = got == mode;
  // Funciones del modo (activarlas por si estaban apagadas)
  radarLink.send1(0x80, 0x00, 1);  // presencia
  delay(200);
  if (mode == MODE_SLEEP) {
    radarLink.send1(0x81, 0x00, 1);  // respiración
    delay(200);
    radarLink.send1(0x85, 0x00, 1);  // pulso
    delay(200);
    radarLink.send1(0x84, 0x00, 1);  // seguimiento del sueño
    delay(200);
  } else {
    radar.dmInstallHeight(cfg.installHeight);
    radar.dmFallConfig(radar.eFallSensitivityC, cfg.fallSens);
    radarLink.send1(0x83, 0x00, 1);  // detección de caídas
    delay(200);
  }
  while (Serial1.available()) Serial1.read();  // descartar respuestas a medias
  radarLink.clearModeData();
  radarMode = got == MODE_FALL || got == MODE_SLEEP ? got : mode;
  radarSwitching = false;
  logf("[radar] modo de trabajo: %u (%s)%s", got, got == MODE_SLEEP ? "sueño" : got == MODE_FALL ? "caídas" : "?",
       ok ? "" : " — no coincide con el pedido");
  if (mode == MODE_FALL) logf("[radar] caídas: altura %d cm, sensibilidad %d", cfg.installHeight, cfg.fallSens);
  eventAdd("sis", String("Radar en modo ") + name + (ok ? "" : " (sin confirmar)"));
  return ok;
}

// Modo que toca ahora: sueño de noche (y hasta que termine la noche en curso), caídas de día.
static uint8_t wantedMode() {
  if (!cfg.fallEnabled || !timeValid()) return MODE_SLEEP;
  if (isNight() || night.active || state == ASLEEP) return MODE_SLEEP;
  return MODE_FALL;
}

// Arranque del C1001 con la librería (bloqueante: esperas de 10 s) y después lectura sin bloquear.
static void radarTask(void *) {
  for (;;) {
    logf("[radar] buscando el C1001...");
    int i = detectRadarPins();
    if (i < 0) {
      logf("[radar] no responde en D2/D3 (¿cables o alimentación?). Reintento en 10 s.");
      vTaskDelay(pdMS_TO_TICKS(10000));
      continue;
    }
    int rx = PIN_PAIRS[i][0], tx = PIN_PAIRS[i][1];
    Serial1.end();
    Serial1.begin(115200, SERIAL_8N1, rx, tx);
    radarLink.begin(&Serial1);
    if (radar.begin() != 0) {
      logf("[radar] responde pero no arrancó. Reintento.");
      continue;
    }
    // radar.begin() espera 10 s: para entonces suele haber hora. Sin hora, modo sueño (luego se ajusta).
    applyRadarMode(wantedMode());
    radarOk = true;
    logf("[radar] C1001 listo%s.", rx == D2 ? " (cables TX/RX cruzados)" : "");
    break;
  }

  // A partir de aquí se escuchan los avisos del radar sin bloquear (RadarLink.h); la librería solo se usa
  // para cambiar de modo.
  radarLink.onChange = [](const char *what, int value, bool report) {
    logf("[radar] %s=%d (%s)", what, value, report ? "aviso" : "consulta");
  };

  uint32_t lastPresence = 0, sleepSince = 0, awakeSince = 0, lastRawPrint = 0;
  uint32_t lastActive = 0, stateSince = millis();
  uint32_t lastQuickQuery = 0, lastSlowQuery = 0;
  uint8_t slowStep = 0;
  bool wasSim = false;
  bool radarSeen = false, movedBeforeLoss = true, lossLogged = false;
  uint8_t activeSecs[60] = {0};  // 1 si hubo movimiento en ese segundo (ventana del último minuto)
  uint32_t curSec = 0;
  bool activeThisSec = false;
  // Tras despertarte por movimiento, el radar suele seguir diciendo "dormido" un rato. Hasta que deje de
  // decirlo, su dato de sueño no cuenta para volver a dormir (si no, despierto <-> dormido en bucle).
  bool radarSleepTrusted = true;
  // Cama: valor estable (con 20 s de margen) y el que se está viendo ahora
  bool bedStable = false, bedRaw = false;
  uint32_t bedRawSince = 0;
  bool bedLeftWhileAsleep = false;
  // Marcar la cama
  uint32_t markUntil = 0, markLastPos = 0, markN = 0;
  int32_t markSx = 0, markSy = 0;
  // Caídas
  uint8_t lastFall = 0, lastStill = 0;
  uint32_t lastModeCheck = 0;

  for (;;) {
    uint32_t now = millis();
    radarLink.poll();

    // ---- Modo del radar ----
    if (now - lastModeCheck > 5000 && !simActive()) {
      lastModeCheck = now;
      uint8_t want = wantedMode();
      if (want != radarMode || radarReconfig) {
        radarReconfig = false;
        if (radarMode == MODE_SLEEP && want == MODE_FALL) {  // antes de salir, pedir las estadísticas de la noche
          radarLink.query(0x84, 0x8F);
          uint32_t t = millis();
          while (millis() - t < 1500) radarLink.poll(), vTaskDelay(pdMS_TO_TICKS(20));
        }
        applyRadarMode(want);
        now = millis();
        // Empezar de cero tras el cambio: si el radar no ve a nadie en 30 s, la habitación queda vacía
        // (si no, "te perdió estando quieto" la dejaba ocupada hasta 3 h).
        lastPresence = now;
        radarSeen = false;
        movedBeforeLoss = true;
        lossLogged = false;
      }
    }

    // Consultas de respaldo, una cada vez para no saturar al radar:
    //  - presencia/movimiento cada 3 s (normalmente ya llegan por aviso)
    //  - el resto en rotación, una cada 2 s (según el modo)
    if (now - lastQuickQuery > 3000) {
      lastQuickQuery = now;
      radarLink.query(0x80, 0x81);
      radarLink.query(0x80, 0x82);
    } else if (now - lastSlowQuery > 2000) {
      lastSlowQuery = now;
      static const uint8_t qSleep[][2] = {{0x84, 0x82}, {0x84, 0x81}, {0x80, 0x84}, {0x80, 0x83}, {0x81, 0x82},
                                          {0x85, 0x82}, {0x81, 0x81}, {0x80, 0x85}};
      static const uint8_t qFall[][2] = {{0x83, 0x81}, {0x80, 0x83}, {0x83, 0x85}};
      if (radarMode == MODE_FALL) {
        slowStep %= 3;
        radarLink.query(qFall[slowStep][0], qFall[slowStep][1]);
        slowStep = (slowStep + 1) % 3;
      } else {
        slowStep %= 8;
        radarLink.query(qSleep[slowStep][0], qSleep[slowStep][1]);
        slowStep = (slowStep + 1) % 8;
      }
    }

    // Lo que ve el radar ahora mismo
    const RadarValues &v = radarLink.v;
    bool active = v.movement == 2 || (v.presence == 1 && v.moveLevel >= ACTIVE_LEVEL);
    bool seen = v.presence == 1 || active;
    if (active) {
      lastActive = now;
      activeThisSec = true;
    }
    if (now / 1000 != curSec) {  // ventana de actividad por segundos
      curSec = now / 1000;
      activeSecs[curSec % 60] = activeThisSec;
      activeThisSec = false;
    }
    uint8_t activeCount = 0;
    for (uint8_t a : activeSecs) activeCount += a;

    // Cuando el radar deja de verte: ¿te moviste justo antes (te fuiste) o estabas quieto (te perdió)?
    if (radarSeen && !seen) {
      movedBeforeLoss = lastActive && now - lastActive < MOVE_BEFORE_EXIT_MS;
      lossLogged = false;
    }
    radarSeen = seen;
    if (seen) lastPresence = now;
    if (!seen && !movedBeforeLoss && !lossLogged && state != EMPTY && now - lastPresence > EMPTY_HOLD_MS) {
      lossLogged = true;
      logf("[estado] el radar dejó de verte sin que te movieras antes: sigues dentro, quieto.");
    }
    bool gone = !seen && ((movedBeforeLoss && now - lastPresence > EMPTY_HOLD_MS) || now - lastPresence > STILL_MAX_MS);

    // Sueño: el dato del propio radar (si lo da) o, de noche, mucho rato sin moverse
    uint8_t sl = seen && radarMode == MODE_SLEEP ? v.sleep : 3;
    bool radarSleeping = sl == 0 || sl == 1;
    bool radarAwake = sl == 2;
    if (!radarSleeping) radarSleepTrusted = true;
    sleepSince = radarSleeping ? (sleepSince ? sleepSince : now) : 0;
    awakeSince = radarAwake ? (awakeSince ? awakeSince : now) : 0;
    bool quietLong = now - lastActive > QUIET_SLEEP_MS && now - stateSince > QUIET_SLEEP_MS;

    // ---- Cama: dato del radar o posición dentro de la zona marcada ----
    bool posFresh = v.posMs && now - v.posMs < POS_FRESH_MS;
    bool inZone = cfg.bedSet && posFresh && v.presence &&
                  hypotf(v.posX - cfg.bedX, v.posY - cfg.bedY) <= cfg.bedR;
    bool bedNow = state != EMPTY && ((radarMode == MODE_SLEEP && v.inBed == 1) || inZone);
    inZoneNow = inZone;
    if (bedNow != bedRaw) bedRaw = bedNow, bedRawSince = now;
    if (bedRaw != bedStable && now - bedRawSince > BED_DEBOUNCE_MS && !radarSwitching) {
      bedStable = bedRaw;
      inBedNow = bedStable;
      bedSensor.setOccupancy(bedStable);
      const char *t = bedStable ? "Se acostó" : "Se levantó";
      logf("[cama] %s (radar en la cama=%u, en la zona=%s)", t, v.inBed, inZone ? "sí" : "no");
      eventAdd("hab", t);
      hookFire(bedStable ? "acostarse" : "levantarse", t);
      if (!bedStable && state == ASLEEP) bedLeftWhileAsleep = true;
    }

    // ---- Marcar la cama: media de las posiciones durante 20 s ----
    if (bedMarkRequested) {
      bedMarkRequested = false;
      markUntil = now + BED_MARK_MS, markN = 0, markSx = 0, markSy = 0, markLastPos = 0;
      logf("[cama] marcando la zona: quédate acostado 20 s...");
    }
    if (markUntil) {
      if (v.posMs && v.posMs != markLastPos) {
        markLastPos = v.posMs;
        markSx += v.posX, markSy += v.posY, markN++;
      }
      if ((int32_t)(now - markUntil) > 0) {
        markUntil = 0;
        if (markN >= 3) {
          cfg.bedX = markSx / (int32_t)markN, cfg.bedY = markSy / (int32_t)markN, cfg.bedSet = true;
          cfg.save();
          logf("[cama] zona guardada: x=%d y=%d cm, radio %d cm (%u posiciones)", cfg.bedX, cfg.bedY, cfg.bedR, markN);
          eventAdd("sis", "Zona de la cama guardada (x " + String(cfg.bedX) + ", y " + String(cfg.bedY) + " cm)");
        } else {
          logf("[cama] no llegaron posiciones del radar (%u). ¿Está en modo sueño y te ve?", markN);
          eventAdd("sis", "No se pudo marcar la cama: el radar no dio la posición");
        }
      }
    }

    // ---- Caídas ----
    if (v.fall != lastFall) {
      lastFall = v.fall;
      fallSensor.setContact(!v.fall);
      if (v.fall) {
        logf("[caída] ¡el radar detecta una posible caída!");
        eventAdd("cai", "Posible caída detectada");
        hookFire("caida", "SPYS: posible caída detectada en la habitación");
      } else {
        logf("[caída] fin del aviso de caída");
      }
    }
    if (v.stillAlarm != lastStill) {
      lastStill = v.stillAlarm;
      if (v.stillAlarm) logf("[caída] el radar avisa de alguien quieto demasiado tiempo");
    }

    lastRaw.presencia = v.presence;
    lastRaw.movimiento = v.movement;
    lastRaw.rango = v.moveLevel;
    lastRaw.distancia = v.distance;
    lastRaw.sueno = v.sleep;
    lastRaw.enCama = v.inBed;
    lastRaw.resp = v.breath;
    if (now - lastRawPrint > 5000) {
      lastRawPrint = now;
      Serial.printf("[raw] modo=%u presencia=%u movimiento=%u rango=%u distancia=%ucm sueño=%u enCama=%u resp=%u pulso=%u pos=%d,%d activo=%u/60\r\n",
                    radarMode, v.presence, v.movement, v.moveLevel, v.distance, v.sleep, v.inBed, v.breath, v.heart,
                    v.posX, v.posY, activeCount);
    }

    if (simActive()) {
      wasSim = true;
    } else if (radarSwitching) {
      // sin datos mientras cambia de modo
    } else {
      if (wasSim) {  // fin de la simulación: reiniciar contadores para no arrastrar datos viejos
        wasSim = false;
        simUntil = 0;
        simNight = false;
        lastPresence = seen ? now : now - EMPTY_HOLD_MS + 5000;
        movedBeforeLoss = true;  // tras simular, que el radar mande sin arrastrar la simulación
        logf("[sim] fin de la simulación, vuelve a mandar el radar.");
        eventAdd("sis", "Fin de la simulación");
      }
      State cur = state, next = cur;
      const char *wakeWhy = "";
      switch (cur) {
        case EMPTY:
          if (seen) next = AWAKE;  // al entrar se enciende al momento
          break;
        case AWAKE:
          if (gone) next = EMPTY;
          else if (radarSleepTrusted && sleepSince && now - sleepSince > SLEEP_CONFIRM_MS &&
                   now - stateSince > SLEEP_CONFIRM_MS) next = ASLEEP;
          else if (isNight() && quietLong) next = ASLEEP;  // de noche, 10 min sin moverse
          break;
        case ASLEEP:
          if (gone) next = EMPTY;
          else if (activeCount >= WAKE_ACTIVE_SECS) next = AWAKE, wakeWhy = "movimiento sostenido";
          else if (awakeSince && now - awakeSince > WAKE_CONFIRM_MS && now - stateSince > WAKE_CONFIRM_MS)
            next = AWAKE, wakeWhy = "el radar dice despierto";
          else if (bedLeftWhileAsleep && seen) next = AWAKE, wakeWhy = "se levantó de la cama";
          break;
      }
      bedLeftWhileAsleep = false;
      if (next != cur) {
        if (cur == ASLEEP && next == AWAKE && radarSleeping) {
          radarSleepTrusted = false;
          logf("[estado] despierto aunque el radar aún dice sueño=%u; se ignora hasta que cambie", sl);
        }
        if (*wakeWhy) logf("[estado] despierto por: %s", wakeWhy);
        state = next;
        stateSince = now;
        if (next == ASLEEP) logf("[estado] dormido por %s", sleepSince && now - sleepSince > SLEEP_CONFIRM_MS ? "el radar" : "10 min sin moverse de noche");
        publish(cur, next, "");
      }
    }

    // ---- Resumen de la noche ----
    if (!simActive() && night.tick(state == ASLEEP, isNight(), bedStable, v, now)) {
      logf("[noche] %s", night.summary().c_str());
      eventAdd("sue", night.summary());
      hookFire("resumen", night.summary());
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// ---- Tarea de los TVs ----
// - Al pasar a DORMIDO dentro del horario, apaga el TV una vez por cada vez que te duermes.
// - Si SPYS aún no está autorizado en el TV, lo intenta cuando el TV esté encendido.
static void tvTask(void *) {
  tvRecamara.begin();
  tvRecamara.setIp(cfg.tvIp);
  logf("[tv] %s (%s): %s", tvRecamara.label(), cfg.tvIp.c_str(), tvRecamara.paired() ? "autorizado" : "sin autorizar todavía");

  bool doneThisSleep = false;
  uint32_t nextPairTry = 60000;
  bool timeLogged = false;

  for (;;) {
    if (tvRecamara.ip() != cfg.tvIp) tvRecamara.setIp(cfg.tvIp);

    if (!timeLogged && timeValid()) {
      timeLogged = true;
      logf("[hora] sincronizada: %s", clockText().c_str());
    }

    if (state != ASLEEP) doneThisSleep = false;

    if (state == ASLEEP && !doneThisSleep && isNight()) {
      doneThisSleep = true;
      if (cfg.tvEnabled) {
        logf("[tv] dormido de noche (%s): apagando TVs.", clockText().c_str());
        String t = offText(tvRecamara.turnOff());
        t.setCharAt(0, toupper(t[0]));
        eventAdd("tv", "Al dormirse: " + t);
      } else {
        logf("[tv] dormido de noche, pero el apagado del TV está desactivado en los ajustes.");
        eventAdd("tv", "Al dormirse: no se apagó el TV (desactivado en los ajustes)");
      }
    }

    if (tvOffRequested) {
      tvOffRequested = false;
      logf("[tv] orden manual: apagar.");
      eventAdd("tv", "Desde la página: " + offText(tvRecamara.turnOff()));
    }

    if (tvCheckRequested) {
      tvCheckRequested = false;
      SamsungTv::Power p = tvRecamara.power();
      logf("[tv] %s (%s): %s, %s.", tvRecamara.label(), cfg.tvIp.c_str(),
           p == SamsungTv::ON ? "encendido" : p == SamsungTv::STANDBY ? "en standby" : "no responde (apagado o IP incorrecta)",
           tvRecamara.paired() ? "SPYS autorizado" : "SPYS sin autorizar");
    }

    bool wantPair = tvPairRequested || (cfg.tvEnabled && !tvRecamara.paired() && millis() > nextPairTry);
    if (wantPair) {
      bool manual = tvPairRequested;
      tvPairRequested = false;
      if (tvRecamara.power() == SamsungTv::ON) {
        bool ok = tvRecamara.pair();
        eventAdd("tv", ok ? "SPYS autorizado en el TV" : "No se pudo autorizar SPYS en el TV");
        nextPairTry = millis() + (ok ? 0 : 10UL * 60 * 1000);  // si no se aceptó, no insistir en 10 min
      } else {
        if (manual) logf("[tv] %s: enciéndelo para poder autorizar SPYS.", tvRecamara.label());
        nextPairTry = millis() + 60000;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ---- Red ----
static String localIp() {
  esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  esp_netif_ip_info_t ip;
  if (!n || esp_netif_get_ip_info(n, &ip) != ESP_OK || ip.ip.addr == 0) return "";
  char b[16];
  snprintf(b, sizeof(b), IPSTR, IP2STR(&ip.ip));
  return b;
}

static int wifiRssi() {
  wifi_ap_record_t ap;
  return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

static volatile uint32_t g_wifiUpSince = 0, g_wifiDownSince = 0;

static void onWifiEvent(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    auto *d = (wifi_event_sta_disconnected_t *)data;
    logf("[wifi] desconectado: motivo=%u rssi=%d", d->reason, d->rssi);
    if (g_wifiUpSince) {  // solo la primera desconexión tras estar conectado
      g_wifiUpSince = 0;
      g_wifiDownSince = millis();
      eventAdd("sis", "Wi-Fi perdido (señal " + String(d->rssi) + " dBm)");
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto *e = (ip_event_got_ip_t *)data;
    logf("[wifi] conectado. Página web: http://" IPSTR "/", IP2STR(&e->ip_info.ip));
    if (g_wifiDownSince) {
      eventAdd("sis", "Wi-Fi recuperado tras " + String((millis() - g_wifiDownSince) / 1000) + " s");
      g_wifiDownSince = 0;
    }
    g_wifiUpSince = millis();
  }
}

// ---- Servidor web ----
static bool auth() {
  if (!cfg.password.length() || web.authenticate("admin", cfg.password.c_str())) return true;
  web.requestAuthentication(BASIC_AUTH, "SPYS");
  return false;
}

static void sendJson(const String &s) { web.send(200, "application/json", s); }

static void handleStatus() {
  if (!auth()) return;
  int32_t left = simActive() ? (int32_t)(simUntil - millis()) / 1000 : 0;
  String s;
  s.reserve(1400);
  s += "{\"state\":\"" + String(stateName(state)) + "\"";
  s += ",\"sim\":{\"active\":" + String(simActive() ? "true" : "false") + ",\"left\":" + String(left) +
       ",\"night\":" + String(simNight ? "true" : "false") + "}";
  s += ",\"radar\":{\"ok\":" + String(radarOk ? "true" : "false") + ",\"raw\":{";
  s += "\"presencia\":" + String(lastRaw.presencia) + ",\"movimiento\":" + String(lastRaw.movimiento) +
       ",\"rango\":" + String(lastRaw.rango) + ",\"distancia\":" + String(lastRaw.distancia) +
       ",\"sueno\":" + String(lastRaw.sueno) + ",\"enCama\":" + String(lastRaw.enCama) +
       ",\"resp\":" + String(lastRaw.resp) + "},\"link\":{\"avisos\":" + String(radarLink.v.reports) + ",\"respuestas\":" + String(radarLink.v.replies) +
       ",\"msDesdeUltima\":" + String(millis() - radarLink.v.lastFrameMs) + "}}";
  {
    const RadarValues &v = radarLink.v;
    uint32_t n = millis();
    auto age = [&](uint32_t ms) { return ms ? String((n - ms) / 1000) : String("null"); };
    s += ",\"mode\":\"" + String(radarSwitching ? "cambiando" : radarMode == MODE_FALL ? "caidas" : radarMode == MODE_SLEEP ? "sueno" : "?") + "\"";
    s += ",\"vital\":{\"pulso\":" + String(v.heart) + ",\"pulsoEdad\":" + age(v.heartMs) + ",\"resp\":" + String(v.breath) +
         ",\"respEdad\":" + age(v.breathMs) + ",\"respEstado\":" + String(v.breathState) + "}";
    s += ",\"pos\":{\"x\":" + String(v.posX) + ",\"y\":" + String(v.posY) + ",\"z\":" + String(v.posZ) + ",\"edad\":" + age(v.posMs) + "}";
    s += ",\"bed\":{\"now\":" + String(inBedNow ? "true" : "false") + ",\"zone\":" + String(inZoneNow ? "true" : "false") +
         ",\"set\":" + String(cfg.bedSet ? "true" : "false") + ",\"x\":" + String(cfg.bedX) + ",\"y\":" + String(cfg.bedY) +
         ",\"r\":" + String(cfg.bedR) + "}";
    s += ",\"fall\":{\"now\":" + String(v.fall ? "true" : "false") + ",\"still\":" + String(v.stillAlarm ? "true" : "false") + "}";
    s += ",\"night\":" + night.liveJson(n);
  }
  s += ",\"matter\":{\"commissioned\":" + String(Matter.isDeviceCommissioned() ? "true" : "false") +
       ",\"online\":" + String(Matter.isOnline() ? "true" : "false") + "}";
  s += ",\"clock\":\"" + clockText() + "\",\"isNight\":" + String(isNight() ? "true" : "false");
  s += ",\"tv\":{\"ip\":\"" + cfg.tvIp + "\",\"paired\":" + String(tvRecamara.paired() ? "true" : "false") + "}";
  s += ",\"cfg\":{\"tvEnabled\":" + String(cfg.tvEnabled ? "true" : "false") + ",\"tvIp\":\"" + cfg.tvIp +
       "\",\"nightStart\":\"" + hhmm(cfg.nightStart) + "\",\"nightEnd\":\"" + hhmm(cfg.nightEnd) +
       "\",\"hasPassword\":" + String(cfg.password.length() ? "true" : "false") +
       ",\"fallEnabled\":" + String(cfg.fallEnabled ? "true" : "false") + ",\"installHeight\":" + String(cfg.installHeight) +
       ",\"fallSens\":" + String(cfg.fallSens) + ",\"bedR\":" + String(cfg.bedR) + "}";
  s += ",\"ip\":\"" + localIp() + "\",\"rssi\":" + String(wifiRssi()) + ",\"uptime\":" + String(millis() / 1000);
  s += ",\"version\":\"" + String(FW_VERSION) + "\"}";
  sendJson(s);
}

static void handleSim() {
  if (!auth()) return;
  String ev = web.arg("ev");
  if (ev == "real") {
    simUntil = millis() - 1;  // la tarea del radar detecta el final y lo registra
    web.send(200, "text/plain", "ok");
    return;
  }
  State s;
  if (ev == "entrar" || ev == "despertar") s = AWAKE;
  else if (ev == "salir") s = EMPTY;
  else if (ev == "dormir") s = ASLEEP;
  else {
    web.send(400, "text/plain", "evento desconocido");
    return;
  }
  uint32_t mins = constrain(web.arg("mins").toInt(), 1, 120);
  simNight = web.arg("night") == "1";
  simUntil = millis() + mins * 60000UL;
  if (simUntil == 0) simUntil = 1;
  State prev = state;
  state = s;
  char why[64];
  snprintf(why, sizeof(why), " (simulado: %s, %lu min%s)", ev.c_str(), (unsigned long)mins, simNight ? ", de noche" : "");
  publish(prev, s, why);
  web.send(200, "text/plain", "ok");
}

static void handleConfigPost() {
  if (!auth()) return;
  Config n = cfg;
  if (web.hasArg("tvEnabled")) n.tvEnabled = web.arg("tvEnabled") == "1";
  if (web.hasArg("tvIp")) {
    if (!validIp(web.arg("tvIp"))) return web.send(400, "text/plain", "IP del TV no válida");
    n.tvIp = web.arg("tvIp");
  }
  if (web.hasArg("nStart")) {
    int v = parseHhmm(web.arg("nStart"));
    if (v < 0) return web.send(400, "text/plain", "hora de inicio no válida");
    n.nightStart = v;
  }
  if (web.hasArg("nEnd")) {
    int v = parseHhmm(web.arg("nEnd"));
    if (v < 0) return web.send(400, "text/plain", "hora de fin no válida");
    n.nightEnd = v;
  }
  if (web.hasArg("fallEnabled")) n.fallEnabled = web.arg("fallEnabled") == "1";
  if (web.hasArg("installHeight")) {
    int h = web.arg("installHeight").toInt();
    if (h < 50 || h > 300) return web.send(400, "text/plain", "altura del radar entre 50 y 300 cm");
    n.installHeight = h;
  }
  if (web.hasArg("fallSens")) n.fallSens = constrain(web.arg("fallSens").toInt(), 0, 3);
  if (web.hasArg("bedR")) n.bedR = constrain(web.arg("bedR").toInt(), 20, 200);
  bool fallChanged = n.fallEnabled != cfg.fallEnabled || n.installHeight != cfg.installHeight || n.fallSens != cfg.fallSens;
  if (web.arg("passClear") == "1") n.password = "";
  else if (web.arg("pass").length()) n.password = web.arg("pass");
  cfg = n;
  cfg.save();
  if (fallChanged && radarMode == MODE_FALL) radarReconfig = true;
  eventAdd("sis", String("Ajustes cambiados: TV ") + (cfg.tvEnabled ? "activado" : "desactivado") + ", IP " + cfg.tvIp +
                      ", horario " + hhmm(cfg.nightStart) + "-" + hhmm(cfg.nightEnd) + ", caídas de día " +
                      (cfg.fallEnabled ? "sí (" + String(cfg.installHeight) + " cm, sensibilidad " + cfg.fallSens + ")" : String("no")));
  logf("[ajustes] TV %s, IP %s, horario %s-%s%s", cfg.tvEnabled ? "activado" : "desactivado", cfg.tvIp.c_str(),
       hhmm(cfg.nightStart).c_str(), hhmm(cfg.nightEnd).c_str(), cfg.password.length() ? ", con contraseña" : "");
  web.send(200, "text/plain", "ok");
}

static void handleUpdateUpload() {
  HTTPUpload &u = web.upload();
  static bool allowed = false;
  if (u.status == UPLOAD_FILE_START) {
    allowed = !cfg.password.length() || web.authenticate("admin", cfg.password.c_str());
    if (!allowed) return;
    esp_wifi_set_ps(WIFI_PS_NONE);  // radio siempre despierta durante la subida: más rápida y sin cortes
    logf("[ota] recibiendo %s...", u.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) logf("[ota] no se pudo empezar: %s", Update.errorString());
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (allowed && !Update.hasError() && Update.write(u.buf, u.currentSize) != u.currentSize)
      logf("[ota] error al escribir: %s", Update.errorString());
  } else if (u.status == UPLOAD_FILE_END) {
    if (!allowed) return;
    if (Update.end(true)) {
      logf("[ota] firmware nuevo de %u bytes verificado.", u.totalSize);
      eventAdd("sis", "Firmware actualizado por Wi-Fi; reiniciando");
    }
    else logf("[ota] firmware rechazado: %s", Update.errorString());
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    logf("[ota] subida interrumpida (¿Wi-Fi débil? %d dBm).", wifiRssi());
  }
}

static void handleUpdateDone() {
  if (!auth()) return;
  if (Update.hasError() || !Update.isFinished()) {
    web.send(500, "text/plain", String("Actualización fallida: ") + Update.errorString());
    return;
  }
  web.send(200, "text/plain", "ok");
  logf("[ota] reiniciando con el firmware nuevo.");
  delay(1000);
  ESP.restart();
}

static void setupWeb() {
  web.on("/", HTTP_GET, [] {
    if (auth()) web.send_P(200, "text/html; charset=utf-8", WEB_PAGE);
  });
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/api/log", HTTP_GET, [] {
    if (auth()) sendJson(logJson(web.arg("since").toInt()));
  });
  web.on("/api/sim", HTTP_POST, handleSim);
  web.on("/api/events", HTTP_GET, [] {
    if (auth()) sendJson(eventsJson());
  });
  web.on("/api/config", HTTP_POST, handleConfigPost);
  web.on("/api/tv/off", HTTP_POST, [] {
    if (!auth()) return;
    tvOffRequested = true;
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/tv/pair", HTTP_POST, [] {
    if (!auth()) return;
    tvPairRequested = true;
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/tv/check", HTTP_POST, [] {
    if (!auth()) return;
    tvCheckRequested = true;
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/bed/mark", HTTP_POST, [] {
    if (!auth()) return;
    bedMarkRequested = true;
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/bed/clear", HTTP_POST, [] {
    if (!auth()) return;
    cfg.bedSet = false;
    cfg.save();
    eventAdd("sis", "Zona de la cama borrada");
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/hooks", HTTP_GET, [] {
    if (!auth()) return;
    String s = "{\"json\":" + String(cfg.hookJson ? "true" : "false") + ",\"hooks\":{";
    for (int i = 0; i < HOOK_COUNT; i++) s += String(i ? "," : "") + "\"" + HOOK_EVENTS[i] + "\":\"" + jsonEsc(cfg.hooks[i]) + "\"";
    sendJson(s + "}}");
  });
  web.on("/api/hooks", HTTP_POST, [] {
    if (!auth()) return;
    for (int i = 0; i < HOOK_COUNT; i++) {
      String u = web.arg(HOOK_EVENTS[i]);
      u.trim();
      if (u.length() && !u.startsWith("http://") && !u.startsWith("https://"))
        return web.send(400, "text/plain", String("La URL de \"") + HOOK_EVENTS[i] + "\" debe empezar por http:// o https://");
      cfg.hooks[i] = u;
    }
    cfg.hookJson = web.arg("json") != "0";
    cfg.save();
    int n = 0;
    for (int i = 0; i < HOOK_COUNT; i++) n += cfg.hooks[i].length() > 0;
    eventAdd("sis", "Webhooks guardados (" + String(n) + " activos)");
    web.send(200, "text/plain", "ok");
  });
  web.on("/api/hooks/test", HTTP_POST, [] {
    if (!auth()) return;
    String ev = web.arg("ev");
    int i = hookIndex(ev);
    if (i < 0) return web.send(400, "text/plain", "evento desconocido");
    if (!cfg.hooks[i].length()) return web.send(400, "text/plain", "ese evento no tiene URL");
    hookFire(ev.c_str(), "Prueba de SPYS (" + ev + ")");
    web.send(200, "text/plain", "ok");
  });
  web.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  web.onNotFound([] { web.send(404, "text/plain", "no encontrado"); });
  web.begin();
}

// ---- Puerto serie (para pruebas por USB) ----
static void handleSerialCommand() {
  static String line;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\n' && ch != '\r') {
      if (line.length() < 40) line += ch;
      continue;
    }
    line.trim();
    if (line == "tv off") tvOffRequested = true;
    else if (line == "tv emparejar") tvPairRequested = true;
    else if (line == "hora") logf("[hora] %s | noche=%s", clockText().c_str(), isNight() ? "si" : "no");
    else if (line == "ip") logf("[wifi] IP: %s", localIp().c_str());
    else if (line.length()) logf("[cmd] comandos: tv off | tv emparejar | hora | ip");
    line = "";
  }
}

static void halt(const char *reason) {
  logf("%s", reason);
  for (;;) delay(1000);
}

void setup() {
  // Ahorro de energía: 80 MHz es lo mínimo con Wi-Fi y basta para Matter + el radar (por defecto, 240 MHz).
  setCpuFrequencyMhz(80);

  setenv("TZ", TIMEZONE, 1);  // hora local desde la primera línea del registro
  tzset();

  Serial.begin(115200);
  delay(1500);
  logInit();
  cfg.load();
  eventLogBegin();
  logf("=== SPYS %s ===", FW_VERSION);
  logf("CPU %u MHz, reinicio por motivo %d", getCpuFrequencyMhz(), (int)esp_reset_reason());
  {
    const char *why;
    switch (esp_reset_reason()) {
      case ESP_RST_POWERON: why = "se conectó a la corriente"; break;
      case ESP_RST_SW: why = "reinicio por software (actualización o comando)"; break;
      case ESP_RST_PANIC: why = "reinicio por un error del firmware"; break;
      case ESP_RST_INT_WDT:
      case ESP_RST_TASK_WDT:
      case ESP_RST_WDT: why = "reinicio por un bloqueo (watchdog)"; break;
      case ESP_RST_BROWNOUT: why = "reinicio por bajada de tensión"; break;
      case ESP_RST_USB: why = "reinicio desde el USB"; break;
      default: why = "reinicio"; break;
    }
    eventAdd("sis", String("SPYS encendido: ") + why);
  }

  button.begin(BOOT_PIN);

  if (!Matter.isNetworkSupported(MATTER_NETWORK_WIFI)) halt("Este build no tiene Wi-Fi para Matter.");
  if (!Matter.isBLECommissioningEnabled()) halt("Este build no tiene emparejamiento Matter por BLE.");
  if (!Matter.selectNetwork(MATTER_NETWORK_WIFI)) halt("selectNetwork(Wi-Fi) falló.");

  // Identidad Matter (Basic Information): fabricante, modelo y nombre del nodo
  Matter.setVendorName(DEVICE_NAME);
  Matter.setProductName(DEVICE_NAME);
  Matter.setDeviceName(DEVICE_NAME);

  roomSensor.begin(false);
  sleepSensor.begin(false);
  bedSensor.begin(false);  // endpoints nuevos al final: los de antes conservan su número en HomeKit
  fallSensor.begin();
  Matter.begin();
  fallSensor.setContact(true);  // cerrado = sin caída

  // Nombre en la red (lo que muestra el router en su lista de dispositivos). Antes de que arranque el DHCP.
  if (esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
    esp_netif_set_hostname(sta, DEVICE_NAME);
    const char *h = nullptr;
    esp_netif_get_hostname(sta, &h);
    logf("[wifi] nombre en la red: %s", h ? h : "?");
  }

  esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, onWifiEvent, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onWifiEvent, nullptr);
  String ip = localIp();
  if (ip.length()) logf("[wifi] conectado. Página web: http://%s/", ip.c_str());

  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");
  setupWeb();
  hooksBegin();

  xTaskCreatePinnedToCore(radarTask, "radar", 6144, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(tvTask, "tv", 8192, nullptr, 1, nullptr, 1);
}

void loop() {
  static bool wasCommissioned = Matter.isDeviceCommissioned();
  static uint32_t lastInfo = 0;

  bool commissioned = Matter.isDeviceCommissioned();
  if (commissioned) wasCommissioned = true;
  if (wasCommissioned && !commissioned) {
    logf("Accesorio eliminado de HomeKit. Reiniciando para volver a emparejar.");
    delay(500);
    ESP.restart();
  }

  if (lastInfo == 0 || millis() - lastInfo > 30000) {
    lastInfo = millis();
    if (!commissioned) {
      Serial.println("[matter] SIN EMPAREJAR. En la app Casa: + > Añadir accesorio.");
      Serial.printf("[matter] Código manual: %s\r\n", Matter.getManualPairingCode().c_str());
      Serial.printf("[matter] QR: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
    } else {
      Serial.printf("[matter] emparejado, online=%s | radar=%s | estado=%s | hora=%s noche=%s | tv=%s | ip=%s\r\n",
                    Matter.isOnline() ? "si" : "no", radarOk ? "ok" : "sin sensor", stateName(state),
                    clockText().c_str(), isNight() ? "si" : "no", tvRecamara.paired() ? "autorizado" : "sin autorizar",
                    localIp().c_str());
    }
  }

  // HomeKit: registrar desconexiones que duren más de 2 minutos (tras arrancar es normal que tarde)
  {
    static bool hkOnline = false, hkReported = true;
    static uint32_t hkChange = 0;
    bool on = Matter.isOnline();
    if (on != hkOnline) {
      hkOnline = on;
      hkChange = millis();
      hkReported = false;
    }
    if (!hkReported && millis() - hkChange > 120000) {
      hkReported = true;
      static bool everOnline = false;
      if (hkOnline) {
        eventAdd("sis", everOnline ? "HomeKit conectado de nuevo" : "HomeKit conectado");
        everOnline = true;
      } else if (everOnline) {
        eventAdd("sis", "HomeKit sin conexión desde hace 2 min");
      }
    }
  }

  eventLogTick();
  web.handleClient();
  handleSerialCommand();

  matterButtonEvent_t ev;
  while ((ev = button.poll()) != MATTER_BUTTON_NONE) {
    if (ev == MATTER_BUTTON_LONG_HOLD) {
      logf("BOOT mantenido: desvinculando de HomeKit.");
      Matter.decommission();
    }
  }
  delay(10);
}

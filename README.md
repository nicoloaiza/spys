# SPYS

Sensor de presencia y sueño para el dormitorio: **Seeed XIAO ESP32-S3 Sense** + radar **DFRobot C1001** (60 GHz).

- Se publica en **HomeKit por Matter** con los sensores de ocupación "Habitación" y "Dormido".
- De noche, al detectar que te dormiste, **apaga el TV Samsung** por la red.
- Página web en `http://<ip-de-SPYS>/`: estado, lecturas del radar, historial de 24 h, simulación de eventos, ajustes y actualización por Wi-Fi.

## Carpetas

| Carpeta | Qué hay |
|---|---|
| `firmware/SPYS/` | Sketch de Arduino (core esp32 3.3.12) |
| `libsrc/DFRobot_HumanDetection/` | Librería del radar (submódulo de GitHub). Copiarla a `~/Documents/Arduino/libraries` |
| `caja/` | Caja y soporte de pared: modelo paramétrico (`spys_cad.py`, build123d), STEP/STL y versión OpenSCAD. Ver `caja/LEEME.md` |
| `tools/` | Monitor y comandos por el puerto serie (pyserial) |

## Compilar e instalar

```bash
arduino-cli compile --fqbn "esp32:esp32:XIAO_ESP32S3:USBMode=hwcdc,CDCOnBoot=default,PSRAM=opi,PartitionScheme=default_8MB" --output-dir build firmware/SPYS
curl -F "firmware=@build/SPYS.ino.bin" http://<ip-de-SPYS>/update
```

Conexiones C1001 → XIAO: VIN→5V, GND→GND, TX→D3, RX→D2 (no usar D6/D7).

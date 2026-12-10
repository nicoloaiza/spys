#!/usr/bin/env python3
"""Monitor en directo de la XIAO de presencia.

Uso:  .venv/bin/python tools/monitor.py [puerto]
Muestra cada lectura del C1001 en una línea legible y lo guarda también en logs/AAAA-MM-DD.log.
Ctrl-C para salir. (Solo un programa puede tener abierto el puerto a la vez.)
"""
import glob
import os
import sys
import time

import serial

MOV = {"0": "nada  ", "1": "quieto", "2": "activo"}
SUENO = {"0": "profundo", "1": "ligero", "2": "despierto", "3": "-"}
GREEN, RED, YELLOW, BLUE, DIM, RESET = "\033[32m", "\033[31m", "\033[33m", "\033[34m", "\033[2m", "\033[0m"


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if not ports:
        sys.exit("No encuentro la XIAO (/dev/cu.usbmodem*). ¿Está enchufada?")
    return ports[0]


def parse_raw(line):
    vals = {}
    for tok in line.split("]", 1)[1].split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            vals[k] = v.replace("cm", "")
    return vals


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else find_port()
    here = os.path.dirname(os.path.abspath(__file__))
    logdir = os.path.join(here, "..", "logs")
    os.makedirs(logdir, exist_ok=True)
    logf = open(os.path.join(logdir, time.strftime("%Y-%m-%d") + ".log"), "a", buffering=1)

    print(f"Escuchando {port}  (Ctrl-C para salir)\n")
    print(f"{'hora':8}  {'presencia':9}  {'movim.':6}  {'rango':>5}  {'dist':>6}  {'sueño':9}  estado HomeKit")
    print("-" * 75)

    p = serial.Serial(port, 115200, timeout=0.2)
    buf = b""
    estado = "?"
    while True:
        try:
            d = p.read(4096)
        except serial.SerialException:
            print(f"{DIM}(puerto perdido, reintentando...){RESET}")
            time.sleep(2)
            try:
                p.close()
                p = serial.Serial(port, 115200, timeout=0.2)
            except serial.SerialException:
                pass
            continue
        buf += d
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode(errors="replace").rstrip()
            now = time.strftime("%H:%M:%S")
            if "0x0500300F" in line or not line:
                continue
            logf.write(f"{now} {line}\n")

            if line.startswith("[raw]"):
                v = parse_raw(line)
                pres = v.get("presencia") == "1"
                pcol = GREEN + "SÍ       " if pres else RED + "no       "
                print(f"{now}  {pcol}{RESET}  {MOV.get(v.get('movimiento'), '?'):6}  "
                      f"{v.get('rango', '?'):>5}  {v.get('distancia', '?'):>4}cm  "
                      f"{SUENO.get(v.get('sueño'), '?'):9}  {estado}")
            elif line.startswith("[estado]"):
                estado = line.split("]", 1)[1].strip()
                print(f"{YELLOW}{now}  >>> CAMBIO DE ESTADO: {estado} (se envía a HomeKit){RESET}")
            elif line.startswith("[matter]"):
                online = "online=si" in line
                if "estado=" in line:
                    estado = line.split("estado=", 1)[1].split()[0]
                print(f"{BLUE}{now}  HomeKit: {'en línea' if online else 'SIN CONEXIÓN'} | estado={estado}{RESET}")
            elif line.startswith("[radar]") or line.startswith("[wifi]") or "Motivo" in line:
                print(f"{DIM}{now}  {line}{RESET}")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nAdiós.")

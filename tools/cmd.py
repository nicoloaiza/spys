"""Envía comandos a la XIAO y muestra la salida.  Uso: cmd.py <segundos> [comando ...]"""
import serial, sys, time, glob
port = sorted(glob.glob("/dev/cu.usbmodem*"))[0]
p = serial.Serial(port, 115200, timeout=0.2)
secs = float(sys.argv[1]); cmds = sys.argv[2:]
end = time.time() + secs; nxt = time.time() + 2
while time.time() < end:
    if cmds and time.time() > nxt:
        c = cmds.pop(0); print(f">>> {c}", flush=True); p.write((c + "\n").encode()); nxt = time.time() + 12
    d = p.read(4096)
    if d: sys.stdout.write(d.decode(errors="replace")); sys.stdout.flush()

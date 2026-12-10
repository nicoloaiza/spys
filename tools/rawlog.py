import serial, sys, time
p = serial.Serial(sys.argv[1], 115200, timeout=0.2)
end = time.time() + float(sys.argv[2])
while time.time() < end:
    try: d = p.read(4096)
    except Exception as e:
        print("[mon]", e); time.sleep(1)
        try: p.close(); p.open()
        except Exception: pass
        continue
    if d: sys.stdout.write(d.decode(errors="replace")); sys.stdout.flush()

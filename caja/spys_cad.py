"""SPYS — caja (base + tapa con pestañas) y soporte de pared inclinado, en CAD paramétrico (build123d).

Genera archivos STEP (sólidos de verdad, con caras planas y curvas; los que importa Shapr3D, Fusion, Onshape...)
y STL (para el laminador). Todas las medidas están en PARAMS y se pueden cambiar desde la línea de comandos.

Uso:
    .venv/bin/python spys_cad.py                      # exporta todo con los valores por defecto
    .venv/bin/python spys_cad.py tilt=50 in_z=9       # cambia parámetros
    .venv/bin/python spys_cad.py --lista              # muestra todos los parámetros y su valor

Salida en la carpeta export/:
    spys_base.step / .stl      base de la caja (fondo en la cama)
    spys_tapa.step / .stl      tapa en posición de impresión (boca abajo, pestañas hacia arriba)
    spys_soporte_<ángulo>.step / .stl   soporte de pared
    spys_montaje_<ángulo>.step         todo montado, para ver el conjunto (no para imprimir)

Ejes: X = a lo ancho (USB-C en -X, antena en +X), Y = pestañas en ±Y, Z = hacia arriba (de la base a la tapa).
En el soporte: la placa está en el plano XY (pegada a la pared), +Z hacia la habitación, +Y hacia arriba.
"""

import math
import sys
from pathlib import Path

from build123d import (
    Align, Box, Compound, Cone, Cylinder, Part, Plane, Polygon, Pos, RectangleRounded, Rot, SlotOverall,
    export_step, export_stl, extrude,
)

PARAMS = {
    # --- Caja ---
    "in_x": 22.4,        # hueco interior (C1001 = 22 × 22 + 0,2 de holgura por lado)
    "in_y": 22.4,
    "in_z": 8.5,         # altura interior (incluye ~1,5 mm para las soldaduras del C1001)
    "wall": 2.0,         # pared
    "floor_t": 1.2,      # fondo
    "lid_t": 1.5,        # tapa: ~media longitud de onda de 60 GHz en PLA
    "corner_r": 1.0,     # radio de las esquinas exteriores
    "radar_t": 1.6,      # grosor de la placa del C1001 (fija la altura de los topes)
    "ledge_w": 2.1,      # ancho de los topes de las esquinas
    "ledge_l": 4.0,      # largo de los topes
    "usb_w": 12.4,       # hueco del USB-C (carcasa del cable)
    "usb_h": 6.6,
    "usb_z": 2.6,        # centro del USB-C sobre el fondo interior
    "ant_w": 5.0,        # ranura del cable de la antena
    "ant_h": 1.6,
    # --- Pestañas ---
    "clip_w": 6.0,       # ancho
    "clip_t": 1.0,       # grosor
    "clip_l": 7.0,       # largo bajo la tapa
    "hook": 0.45,        # cuánto entra el gancho en la pared (más = cierre más duro)
    "hook_ramp": 1.0,    # altura de la rampa de entrada
    "hook_flat": 0.6,    # parte recta del gancho
    "win_slack": 0.25,   # margen de la ventana por encima del gancho (más = más fácil de cerrar, algo más de juego)
    "chan_clear": 0.15,  # holgura entre pestaña y canal (profundidad)
    "clip_gap": 0.05,    # cuánto queda la pestaña metida respecto a la pared exterior
    # --- Soporte de pared ---
    "tilt": 45.0,        # grados hacia abajo; atan(altura sobre el pecho / distancia al pecho)
    "clr": 0.2,          # holgura caja-bandeja
    "rim_t": 1.6,        # borde de la bandeja
    "rim_h": 1.5,        # alto del borde (por debajo de los canales de las pestañas)
    "tray_f": 2.0,       # fondo de la bandeja
    "plate_t": 3.0,      # placa de pared
    "screw_d": 3.6,      # tornillo
    "screw_head": 7.2,   # cabeza avellanada
    "hole_gap": 7.0,     # distancia de cada tornillo al borde de la bandeja
}


def derived(p):
    d = dict(p)
    d["out_x"] = p["in_x"] + 2 * p["wall"]
    d["out_y"] = p["in_y"] + 2 * p["wall"]
    d["base_h"] = p["floor_t"] + p["in_z"]
    d["ledge_z"] = d["base_h"] - p["radar_t"]
    d["chan_d"] = p["clip_t"] + p["chan_clear"]
    d["chan_w"] = p["clip_w"] + 0.6
    d["win_w"] = p["clip_w"] - 0.6
    d["hook_w"] = d["win_w"] - 0.6
    d["clip_tip"] = d["base_h"] - p["clip_l"]
    d["hook_top"] = d["clip_tip"] + p["hook_ramp"] + p["hook_flat"]
    d["catch_z"] = d["hook_top"] + p["win_slack"]
    d["chan_bottom"] = d["base_h"] - p["clip_l"] - 1
    return d


def rounded_box(x, y, z, r):
    return extrude(RectangleRounded(x, y, r), z)


def box_at(x0, y0, z0, dx, dy, dz):
    return Pos(x0, y0, z0) * Box(dx, dy, dz, align=(Align.MIN, Align.MIN, Align.MIN))


# ---------------------------------------------------------------- caja
def make_base(d):
    shell = rounded_box(d["out_x"], d["out_y"], d["base_h"], d["corner_r"])
    shell -= box_at(-d["in_x"] / 2, -d["in_y"] / 2, d["floor_t"], d["in_x"], d["in_y"], d["in_z"] + 1)
    # topes de las esquinas para el C1001 (también guían la XIAO)
    for sx in (-1, 1):
        for sy in (-1, 1):
            x0 = d["in_x"] / 2 - d["ledge_l"] if sx > 0 else -d["in_x"] / 2
            y0 = d["in_y"] / 2 - d["ledge_w"] if sy > 0 else -d["in_y"] / 2
            shell += box_at(x0, y0, 0, d["ledge_l"], d["ledge_w"], d["ledge_z"])
    # hueco USB-C (pared -X)
    usb = Plane.YZ.offset(-d["out_x"] / 2 - 1) * Pos(0, d["floor_t"] + d["usb_z"]) * SlotOverall(d["usb_w"], d["usb_h"])
    shell -= extrude(usb, d["wall"] + 2)
    # ranura de la antena (pared +X)
    shell -= box_at(d["out_x"] / 2 - d["wall"] - 1, -d["ant_w"] / 2, d["floor_t"], d["wall"] + 2, d["ant_w"], d["ant_h"])
    # canales y ventanas de las pestañas (±Y)
    for sy in (-1, 1):
        y_chan = d["out_y"] / 2 - d["chan_d"] if sy > 0 else -d["out_y"] / 2 - 1
        shell -= box_at(-d["chan_w"] / 2, y_chan, d["chan_bottom"], d["chan_w"], d["chan_d"] + 1, d["clip_l"] + 2)
        y_win = d["in_y"] / 2 - 1 if sy > 0 else -d["out_y"] / 2 - 1
        win_h = d["catch_z"] - d["chan_bottom"]
        shell -= box_at(-d["win_w"] / 2, y_win, d["chan_bottom"], d["win_w"], d["wall"] + 2, win_h)
    return shell


def make_clip(d, sy):
    y_out = sy * (d["out_y"] / 2 - d["clip_gap"])
    y_in = sy * (d["out_y"] / 2 - d["clip_gap"] - d["clip_t"])
    z0 = d["clip_tip"]
    body = box_at(-d["clip_w"] / 2, min(y_out, y_in), z0, d["clip_w"], d["clip_t"], d["clip_l"] + 0.01)
    # gancho: rampa abajo para entrar, cara plana arriba que retiene
    pts = [
        (y_in, z0),
        (y_in - sy * d["hook"], z0 + d["hook_ramp"]),
        (y_in - sy * d["hook"], d["hook_top"]),
        (y_in, d["hook_top"]),
    ]
    # extrusión simétrica: no depende del sentido de los puntos del perfil
    prof = Plane.YZ * Polygon(*pts, align=None)
    return body + extrude(prof, d["hook_w"] / 2, both=True)


def make_lid_assembled(d):
    lid = Pos(0, 0, d["base_h"]) * rounded_box(d["out_x"], d["out_y"], d["lid_t"], d["corner_r"])
    for sy in (-1, 1):
        lid += make_clip(d, sy)
    return lid


def make_lid_print(d):
    return Pos(0, 0, d["base_h"] + d["lid_t"]) * Rot(180, 0, 0) * make_lid_assembled(d)


# ---------------------------------------------------------------- soporte
def wall_frame(d):
    """Lleva de coordenadas de la caja (fondo en z=0) a coordenadas de la pared (placa en z=0..plate_t)."""
    t = math.radians(d["tilt"])
    ty = d["out_y"] / 2 + d["clr"] + d["rim_t"]
    lift = d["plate_t"] + ty * math.sin(t) + d["tray_f"] * math.cos(t)
    return Pos(0, 0, lift) * Rot(d["tilt"], 0, 0), t, ty, lift


def make_mount(d):
    T, t, ty, lift = wall_frame(d)
    tx = d["out_x"] / 2 + d["clr"] + d["rim_t"]

    # bandeja (coordenadas de la caja)
    tray = Pos(0, 0, -d["tray_f"]) * rounded_box(2 * tx, 2 * ty, d["tray_f"], 2)
    rim = rounded_box(2 * tx, 2 * ty, d["rim_h"], 2)
    rim -= Pos(0, 0, -1) * rounded_box(d["out_x"] + 2 * d["clr"], d["out_y"] + 2 * d["clr"], d["rim_h"] + 2, d["corner_r"] + d["clr"])
    rim -= box_at(-tx - 1, -(d["usb_w"] / 2 + 1), -1, d["rim_t"] + d["clr"] + 2, d["usb_w"] + 2, d["rim_h"] + 2)  # lado USB abierto
    rim -= box_at(tx - d["rim_t"] - d["clr"] - 1, -(d["ant_w"] / 2 + 1), -1, d["rim_t"] + d["clr"] + 2, d["ant_w"] + 2, d["rim_h"] + 2)
    mount = T * (tray + rim)

    # cuña maciza entre la bandeja y la placa (perfil en YZ extruido a lo ancho)
    def to_wall(y, z):
        return (y * math.cos(t) - z * math.sin(t), lift + y * math.sin(t) + z * math.cos(t))

    p_lo = to_wall(-ty, -d["tray_f"])
    p_hi = to_wall(ty, -d["tray_f"])
    wedge_pts = [p_lo, p_hi, (p_hi[0], d["plate_t"] - 0.01), (p_lo[0], d["plate_t"] - 0.01)]
    wedge = extrude(Plane.YZ * Polygon(*wedge_pts, align=None), tx, both=True)
    mount += wedge

    # placa de pared con dos tornillos avellanados
    y_lo = -ty * math.cos(t) - 0.5
    y_hi = ty * math.cos(t) + d["tray_f"] * math.sin(t) + 0.5
    py0 = y_lo - d["hole_gap"] - 5
    py1 = y_hi + d["hole_gap"] + 5
    plate = Pos(0, (py0 + py1) / 2, 0) * rounded_box(2 * tx + 4, py1 - py0, d["plate_t"], 2)
    cs_h = (d["screw_head"] - d["screw_d"]) / 2
    for y in (y_lo - d["hole_gap"], y_hi + d["hole_gap"]):
        plate -= Pos(0, y, -1) * Cylinder(d["screw_d"] / 2, d["plate_t"] + 2, align=(Align.CENTER, Align.CENTER, Align.MIN))
        plate -= Pos(0, y, d["plate_t"] - cs_h) * Cone(d["screw_d"] / 2, d["screw_head"] / 2, cs_h + 0.01,
                                                        align=(Align.CENTER, Align.CENTER, Align.MIN))
    return mount + plate


# ---------------------------------------------------------------- main
def main(argv):
    p = dict(PARAMS)
    if "--lista" in argv:
        for k, v in p.items():
            print(f"{k:12s} = {v}")
        return
    for a in argv:
        if "=" in a:
            k, v = a.split("=", 1)
            if k not in p:
                sys.exit(f"Parámetro desconocido: {k}. Usa --lista para verlos.")
            p[k] = float(v)
    d = derived(p)
    out = Path(__file__).parent / "export"
    out.mkdir(exist_ok=True)
    ang = f"{d['tilt']:g}"

    base = make_base(d)
    lid_print = make_lid_print(d)
    mount = make_mount(d)
    T = wall_frame(d)[0]
    assembly = Compound(label="SPYS montaje", children=[
        Part(mount, label="soporte"), Part(T * base, label="base"), Part(T * make_lid_assembled(d), label="tapa")])

    for name, shape in [("spys_base", base), ("spys_tapa", lid_print), (f"spys_soporte_{ang}", mount)]:
        export_step(shape, str(out / f"{name}.step"))
        export_stl(shape, str(out / f"{name}.stl"))
        bb = shape.bounding_box()
        print(f"{name}: {bb.size.X:.1f} × {bb.size.Y:.1f} × {bb.size.Z:.1f} mm, volumen {shape.volume:.0f} mm³")
    export_step(assembly, str(out / f"spys_montaje_{ang}.step"))
    print(f"spys_montaje_{ang}.step: conjunto montado")


if __name__ == "__main__":
    main(sys.argv[1:])

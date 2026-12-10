// SPYS — caja para XIAO ESP32-S3 (sin placa de cámara) + radar DFRobot C1001 (22 × 22 mm)
//
// Disposición (apiladas):
//   - XIAO en el fondo, componentes hacia arriba, con el USB-C hacia la pared -X (hueco para el cable).
//   - C1001 arriba, con el radar mirando a la tapa, apoyado en cuatro topes de las esquinas.
//   - La tapa (1,5 mm maciza) queda justo encima del radar.
// Cierre sin tornillos: dos pestañas en la tapa bajan por canales de las paredes ±Y y se enganchan en
// unas ventanas. Para abrir, mete una uña por debajo de la pestaña (el canal sigue 1 mm más abajo) y tira.
//
// Impresión (PLA o PETG, boquilla 0,4, capa 0,2):
//   - base: tal cual, con el fondo en la cama.
//   - tapa: boca abajo (cara exterior en la cama), con las pestañas hacia arriba. Sin soportes.
//   - Para el radar, la tapa debe ser maciza: 100 % de relleno o "solo perímetros/capas sólidas".
//
// Exporta con:  openscad -D 'part="base"' -o base.stl spys_caja.scad   (part = "base" | "tapa" | "montaje")

part = "montaje";

// ---------- Medidas ----------
in_x = 22.4;      // hueco interior (C1001 = 22 × 22 + 0,2 de holgura por lado)
in_y = 22.4;
in_z = 8.5;       // altura interior: del fondo a la cara interior de la tapa (incluye ~1,5 mm para las soldaduras del C1001)
wall = 2.0;       // pared
floor_t = 1.2;    // fondo
lid_t = 1.5;      // tapa: ~media longitud de onda de 60 GHz en PLA, deja pasar bien el radar
fit = 0.15;       // holgura de encaje

out_x = in_x + 2 * wall;
out_y = in_y + 2 * wall;
base_h = floor_t + in_z;

// C1001 sobre topes en las esquinas
radar_t = 1.6;                     // grosor de la placa del C1001
ledge_z = floor_t + in_z - radar_t; // altura a la que apoya la placa del radar
ledge_w = 2.1;                     // ancho del tope (deja 18,2 mm libres para la XIAO de 17,8)
ledge_l = 4.0;                     // largo del tope en cada esquina

// USB-C de la XIAO (pared -X). Hueco para el conector del cable (carcasa ~12 × 6,5 mm)
usb_w = 12.4;
usb_h = 6.6;
usb_zc = floor_t + 2.6;            // centro del conector: PCB 1,0 + mitad del receptáculo 3,26

// Ranura para el cable de la antena Wi-Fi (pared +X, a ras del fondo)
ant_w = 5.0;
ant_h = 1.6;

// Pestañas (en las caras ±Y)
clip_w = 6.0;     // ancho de la pestaña
clip_t = 1.0;     // grosor de la pestaña
clip_l = 7.0;     // largo de la pestaña (bajo la tapa): larga para que doble sin romperse (~1,4 % de deformación)
hook = 0.45;      // cuánto entra el gancho en la pared
hook_ramp = 1.0;  // altura de la rampa de entrada del gancho
hook_flat = 0.6;  // parte recta del gancho por encima de la rampa
win_slack = 0.25; // margen extra de la ventana para que el gancho llegue aunque la impresión salga justa
chan_d = clip_t + 0.15;  // profundidad del canal en la pared
chan_w = clip_w + 0.6;   // ancho del canal
win_w = clip_w - 0.6;    // ventana pasante donde engancha (5,4 mm)
clip_tip = base_h - clip_l;                    // punta de la pestaña con la tapa cerrada
hook_top = clip_tip + hook_ramp + hook_flat;   // cara de retención del gancho
catch_z = hook_top + win_slack;                // borde superior de la ventana
chan_bottom = base_h - clip_l - 1;      // fondo del canal
win_h = catch_z - chan_bottom;          // la ventana llega hasta el fondo del canal

$fn = 48;

module rounded_box(x, y, z, r = 1.0) {
  hull() for (sx = [-1, 1], sy = [-1, 1])
    translate([sx * (x / 2 - r), sy * (y / 2 - r), 0]) cylinder(r = r, h = z);
}

// ---------- Base ----------
module base() {
  difference() {
    union() {
      difference() {
        rounded_box(out_x, out_y, base_h);
        translate([-in_x / 2, -in_y / 2, floor_t]) cube([in_x, in_y, in_z + 1]);
      }
      // topes de las esquinas para el C1001 (también guían la XIAO por los lados)
      for (sx = [-1, 1], sy = [-1, 1])
        translate([sx > 0 ? in_x / 2 - ledge_l : -in_x / 2, sy > 0 ? in_y / 2 - ledge_w : -in_y / 2, 0])
          cube([ledge_l, ledge_w, ledge_z]);
    }

    // hueco del USB-C (pared -X), redondeado; baja un poco por el fondo para la carcasa del cable
    translate([-out_x / 2 - 1, 0, usb_zc])
      rotate([0, 90, 0])
        hull() for (s = [-1, 1]) translate([0, s * (usb_w / 2 - usb_h / 2), 0]) cylinder(d = usb_h, h = wall + 2);

    // ranura de la antena (pared +X)
    translate([out_x / 2 - wall - 1, -ant_w / 2, floor_t]) cube([wall + 2, ant_w, ant_h]);

    // canales y ventanas de las pestañas (caras ±Y)
    for (sy = [-1, 1]) {
      // canal exterior: desde arriba hasta 1 mm por debajo del final de la pestaña (para la uña)
      translate([-chan_w / 2, sy > 0 ? out_y / 2 - chan_d : -out_y / 2 - 1, base_h - clip_l - 1])
        cube([chan_w, chan_d + 1, clip_l + 2]);
      // ventana pasante donde entra el gancho
      translate([-win_w / 2, sy > 0 ? in_y / 2 - 1 : -out_y / 2 - 1, catch_z - win_h])
        cube([win_w, wall + 2, win_h]);
    }
  }
}

// ---------- Tapa ----------
// Pestaña en coordenadas de la base (z hacia arriba). El gancho tiene rampa por abajo para entrar solo
// y cara plana arriba que retiene.
module clip(sy) {
  y_out = sy * (out_y / 2 - 0.05);           // cara exterior de la pestaña (casi a ras)
  y_in = sy * (out_y / 2 - 0.05 - clip_t);   // cara interior
  z0 = clip_tip;
  // cuerpo
  translate([-clip_w / 2, min(y_out, y_in), z0]) cube([clip_w, clip_t, clip_l + 0.01]);
  // gancho: perfil en el plano YZ extruido a lo ancho
  hook_w = win_w - 0.6;   // 4,8 mm
  z_catch = hook_top;   // cara de retención (la ventana queda win_slack por encima)
  translate([-hook_w / 2, 0, 0])
    rotate([90, 0, 90])
      linear_extrude(hook_w)
        polygon([
          [y_in, z0],
          [y_in - sy * hook, z0 + hook_ramp],  // rampa de entrada
          [y_in - sy * hook, z_catch],
          [y_in, z_catch]
        ]);
}

module lid_assembled() {
  // placa
  translate([0, 0, base_h]) rounded_box(out_x, out_y, lid_t);
  for (sy = [-1, 1]) clip(sy);
}

module lid_print() {
  // boca abajo: la cara exterior de la tapa en la cama
  translate([0, 0, base_h + lid_t]) rotate([180, 0, 0]) lid_assembled();
}

// ---------- Placas (solo para el montaje) ----------
module boards() {
  // XIAO 21 × 17,8 × 1,0 con escudo y USB-C
  color("darkgreen") translate([-in_x / 2 + 0.3, -17.8 / 2, floor_t]) cube([21, 17.8, 1.0]);
  color("silver") translate([-in_x / 2 + 3, -6, floor_t + 1.0]) cube([12, 12, 2.4]);
  color("silver") translate([-in_x / 2 - 0.6, -4.47, floor_t + 1.0]) cube([7.3, 8.94, 3.26]);
  // C1001
  color("royalblue") translate([-11, -11, ledge_z]) cube([22, 22, radar_t]);
}

if (part == "base") base();
else if (part == "tapa") lid_print();
else if (part == "montaje") {
  color("lightgray") base();
  boards();
  color("white", 0.55) translate([0, 0, 4]) lid_assembled();  // tapa levantada 4 mm para verlo
}

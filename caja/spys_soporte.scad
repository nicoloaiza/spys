// SPYS — soporte de pared inclinado para la caja (spys_caja.scad), para la pared del cabecero.
//
// La caja se encaja en una bandeja inclinada hacia abajo para que el radar apunte al pecho.
//   - El USB-C queda hacia un lado (paralelo a la pared), así el cable sale de lado y baja por detrás del cabecero.
//   - La caja se puede sacar del soporte (para abrir la tapa o desenchufar). Un trozo de cinta de doble cara
//     entre la caja y la bandeja evita que se salga.
//   - Se fija a la pared con 2 tornillos (Ø3,5 mm, cabeza avellanada) o con tiras adhesivas tipo Command.
//
// Cómo elegir la inclinación (tilt):
//   tilt = atan(altura del radar sobre el pecho / distancia horizontal del cabecero al pecho)
//   Ej.: radar 60 cm por encima del colchón y pecho a 50 cm del cabecero -> atan(60/50) ≈ 50°.
//   Si no lo tienes claro, 45° funciona bien para un radar a ~50–70 cm sobre el colchón.
//
// Impresión: con la placa de pared en la cama (tal cual sale el STL). No necesita soportes hasta ~55°.
//
// Exporta con:  openscad -D 'tilt=45' -o spys_soporte_45.stl spys_soporte.scad
//               openscad -D 'vista="montaje"' -o montaje.png spys_soporte.scad

include <spys_caja.scad>
part = "none";        // no dibujar nada de spys_caja.scad por sí solo

tilt = 45;            // grados hacia abajo respecto a mirar de frente (0 = perpendicular a la pared)
vista = "soporte";    // "soporte" | "montaje"

clr = 0.2;            // holgura entre la caja y la bandeja
rim_t = 1.6;          // pared del borde de la bandeja
rim_h = 1.5;          // alto del borde (por debajo de los canales de las pestañas, que empiezan a 1,7 mm)
tray_f = 2.0;         // fondo de la bandeja
plate_t = 3.0;        // placa de pared
screw_d = 3.6;        // tornillo
screw_head = 7.2;     // cabeza avellanada

tx = out_x / 2 + clr + rim_t;   // media bandeja en X (horizontal en la pared)
ty = out_y / 2 + clr + rim_t;   // media bandeja en Y (hacia arriba en la pared, antes de inclinar)

// Bandeja en coordenadas de la caja (fondo de la caja en z = 0, centrada)
module tray_floor() {
  translate([0, 0, -tray_f]) rounded_box(2 * tx, 2 * ty, tray_f, 2);
}

module tray() {
  tray_floor();
  difference() {
    rounded_box(2 * tx, 2 * ty, rim_h, 2);
    translate([0, 0, -1]) rounded_box(out_x + 2 * clr, out_y + 2 * clr, rim_h + 2, 1.2);
    // lado del USB (-X): abierto salvo dos topes en las esquinas
    translate([-tx - 1, -(usb_w / 2 + 1), -1]) cube([rim_t + clr + 2, usb_w + 2, rim_h + 2]);
    // lado de la antena (+X): hueco para el cable
    translate([tx - rim_t - clr - 1, -(ant_w / 2 + 1), -1]) cube([rim_t + clr + 2, ant_w + 2, rim_h + 2]);
  }
}

// De coordenadas de la caja a coordenadas de la pared (placa en z = 0..plate_t, +Z hacia la habitación,
// +Y hacia arriba). La caja se inclina alrededor del eje X para que su tapa mire hacia abajo.
lift = plate_t + ty * sin(tilt) + tray_f * cos(tilt);
module to_wall() {
  translate([0, 0, lift]) rotate([tilt, 0, 0]) children();
}

// Extensión vertical de la bandeja vista desde la pared (para dimensionar la placa)
y_lo = -ty * cos(tilt) - 0.5;
y_hi = ty * cos(tilt) + tray_f * sin(tilt) + 0.5;
plate_x = 2 * tx + 4;
hole_gap = 7;                                   // distancia de cada tornillo al borde de la bandeja
plate_y0 = y_lo - hole_gap - 5;
plate_y1 = y_hi + hole_gap + 5;

module plate() {
  difference() {
    translate([-plate_x / 2, plate_y0, 0])
      hull() for (x = [2, plate_x - 2], y = [2, plate_y1 - plate_y0 - 2]) translate([x, y, 0]) cylinder(r = 2, h = plate_t);
    for (y = [y_lo - hole_gap, y_hi + hole_gap]) translate([0, y, 0]) {
      translate([0, 0, -1]) cylinder(d = screw_d, h = plate_t + 2);
      translate([0, 0, plate_t - (screw_head - screw_d) / 2]) cylinder(d1 = screw_d, d2 = screw_head, h = (screw_head - screw_d) / 2 + 0.01);
    }
  }
}

module soporte() {
  plate();
  to_wall() tray();
  // cuña maciza entre la bandeja y la placa
  hull() {
    to_wall() translate([0, 0, -tray_f]) rounded_box(2 * tx, 2 * ty, 0.01, 2);
    translate([0, 0, plate_t - 0.01]) linear_extrude(0.01) projection() to_wall() tray_floor();
  }
}

if (vista == "montaje") {
  color("lightgray") soporte();
  to_wall() {
    color("steelblue") base();
    color("white") lid_assembled();
  }
} else if (vista == "soporte") {
  soporte();
}

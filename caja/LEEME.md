# Caja y soporte de SPYS

## Archivos

| Archivo | Qué es |
|---|---|
| `spys_cad.py` | **Modelo principal, paramétrico.** Genera todo lo de `export/`. |
| `export/spys_base.step` / `.stl` | Base de la caja (fondo en la cama). |
| `export/spys_tapa.step` / `.stl` | Tapa en posición de impresión (boca abajo, pestañas hacia arriba). |
| `export/spys_soporte_45.step` / `.stl` | Soporte de pared inclinado 45°. |
| `export/spys_montaje_45.step` | Conjunto montado (soporte + base + tapa) para verlo, no para imprimir. |
| `spys_caja.scad`, `spys_soporte.scad` | Versión anterior en OpenSCAD (misma geometría). |

Los `.step` son sólidos con caras reales (planos, cilindros, conos): se importan en **Shapr3D**, Fusion, Onshape,
FreeCAD, etc. Los `.stl` son mallas para el laminador.

## Cambiar medidas

Todas las medidas están en `PARAMS`, al principio de `spys_cad.py`, con un comentario cada una. Se pueden cambiar
sin tocar el archivo:

```bash
cd ~/Local/Personal/XiaoPresencia/caja
.venv/bin/python spys_cad.py --lista            # ver todos los parámetros
.venv/bin/python spys_cad.py tilt=50            # soporte a 50°
.venv/bin/python spys_cad.py in_z=9 hook=0.35   # caja más alta y pestañas más suaves
```

Los más útiles:

| Parámetro | Por defecto | Para qué |
|---|---|---|
| `tilt` | 45 | Inclinación del soporte: `atan(altura del radar sobre el pecho / distancia al pecho)` |
| `in_z` | 8,5 | Altura interior de la caja (sube si las soldaduras no caben) |
| `hook` | 0,45 | Cuánto engancha la pestaña: menos = cierra más suave |
| `win_slack` | 0,25 | Margen de la ventana: menos = cierre más firme, más = más fácil de cerrar |
| `clr` | 0,2 | Holgura entre la caja y la bandeja del soporte |
| `lid_t` | 1,5 | Grosor de la tapa (1,5 mm deja pasar bien los 60 GHz del radar en PLA) |

## En Shapr3D

1. Importa el `.step` (Archivo → Importar). Cada pieza entra como un cuerpo sólido.
2. Shapr3D no recibe el historial ni los parámetros de un archivo importado: entra la geometría final. Para
   retocar algo puntual puedes seleccionar una cara y moverla/desplazarla (por ejemplo, alargar una pestaña o
   ensanchar el hueco del USB).
3. Para cambios de medidas "de verdad" (que se recalculen todas las piezas a la vez: altura, ángulo, pestañas),
   cambia el parámetro con `spys_cad.py` y vuelve a importar el `.step`.

## Ejes

- Caja: X a lo ancho (USB-C en -X, antena en +X), Y con las pestañas en ±Y, Z de la base a la tapa.
- Soporte: la placa en el plano XY (contra la pared), +Z hacia la habitación, +Y hacia arriba.

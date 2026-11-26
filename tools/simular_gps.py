"""Simulador de GPS para probar la geocerca sin salir a la calle.

Envia tramas $GPGGA a 1 Hz: origen (0 m), 15 m, 31 m, 29 m y vuelta a 0 m,
y despues 4 s de silencio para comprobar la perdida de senal.

Uso mas sencillo (sin cables extra): por el puerto COM del ST-LINK de la Nucleo
(USART2, 115200). Se muestran tambien las lineas de estado que envia la placa.

    python tools/simular_gps.py --puerto COM5

Con un adaptador USB-UART de 3,3 V conectado a PA10 (USART1, como el GPS real):

    python tools/simular_gps.py --puerto COM7 --baudios 4800

Sin --puerto solo imprime las tramas. Requiere pyserial: pip install pyserial
"""
import argparse
import threading
import time

M_POR_GRADO = 111194.92664455874  # metros por grado de latitud (R = 6371 km)
LAT0, LON0 = 43.27095019229442, -2.939691651825201   # Universidad de Deusto, Bilbao

ESCENARIO = [  # (distancia en m, segundos)
    (0, 10),   # pulsar PB3 o el boton azul B1 durante esta fase
    (15, 5),   # amarillo ~50 %
    (31, 5),   # rojo encendido, amarillo 100 %
    (29, 5),   # rojo apagado
    (0, 5),    # amarillo apagado
]


def coordenada(valor, es_latitud):
    absoluto = abs(valor)
    grados = int(absoluto)
    minutos = (absoluto - grados) * 60
    if es_latitud:
        return f"{grados:02d}{minutos:08.5f}", "N" if valor >= 0 else "S"
    return f"{grados:03d}{minutos:08.5f}", "E" if valor >= 0 else "W"


def gga(latitud, longitud, segundo, calidad=1):
    lat, ns = coordenada(latitud, True)
    lon, ew = coordenada(longitud, False)
    cuerpo = (f"GPGGA,1200{segundo % 60:02d}.00,{lat},{ns},{lon},{ew},"
              f"{calidad},08,0.9,0.0,M,0.0,M,,")
    suma = 0
    for c in cuerpo:
        suma ^= ord(c)
    return f"${cuerpo}*{suma:02X}\r\n"


def lector(puerto, parar):
    """Muestra lo que envia la placa (telemetria por USART2)."""
    while not parar.is_set():
        try:
            linea = puerto.readline().decode("ascii", "replace").strip()
        except Exception:
            return
        if linea:
            print(f"    placa> {linea}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--puerto", help="Puerto serie, p. ej. COM5")
    parser.add_argument("--baudios", type=int, default=115200,
                        help="115200 para el ST-LINK (USART2), 4800 para PA10 (USART1)")
    args = parser.parse_args()

    puerto = None
    parar = threading.Event()
    if args.puerto:
        import serial  # pyserial
        puerto = serial.Serial(args.puerto, args.baudios, timeout=0.2)
        threading.Thread(target=lector, args=(puerto, parar), daemon=True).start()

    segundo = 0
    for distancia, muestras in ESCENARIO:
        aviso = "  <-- PULSA EL BOTON AHORA" if segundo == 0 else ""
        print(f"Distancia simulada: {distancia} m{aviso}", flush=True)
        for _ in range(muestras):
            trama = gga(LAT0 + distancia / M_POR_GRADO, LON0, segundo)
            segundo += 1
            if puerto:
                puerto.write(trama.encode("ascii"))
                time.sleep(1)
            else:
                print(trama, end="")

    if puerto:
        print("Silencio 4 s: verde rapido, amarillo apagado, rojo conserva.", flush=True)
        time.sleep(4)
        parar.set()
        puerto.close()


if __name__ == "__main__":
    main()

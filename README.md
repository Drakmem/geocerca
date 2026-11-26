# Geocerca GPS – NUCLEO-F091RC

Pulsas un botón y la placa guarda tu posición GPS como origen. A partir de ahí:

| LED | Pin | Comportamiento |
|---|---|---|
| Amarillo | PB4 (D5), TIM3_CH1 PWM 1 kHz | Brillo = distancia / 30 m (100 % en el límite). Apagado sin GPS u origen |
| Rojo | PA8 (D7) | Encendido si d > 30 m; apagado con d ≤ 30 m. Sin GPS conserva su estado |
| Verde LD2 | PA5 (integrado) | Rápido 5 Hz = sin GPS · lento 1 Hz = listo para guardar · fijo = origen guardado |

Todos los ajustes (radio, satélites mínimos, HDOP, tiempos de parpadeo...) están en
`Core/Inc/config.h`.

## Estructura del proyecto

```
geocerca/
├── Core/
│   ├── Inc/
│   │   ├── config.h      ← parámetros ajustables (radio 30 m, tiempos...)
│   │   ├── nmea.h        ← lectura de tramas del GPS
│   │   ├── geocerca.h    ← lógica de la zona
│   │   ├── app.h         ← aplicación (LEDs, botones, telemetría)
│   │   └── main.h ...    ← generados por CubeMX (pines)
│   └── Src/
│       ├── main.c        ← solo reloj y periféricos (CubeMX) + llamadas a app.c
│       ├── app.c         ← bucle principal, UART, botones, LEDs, telemetría
│       ├── geocerca.c    ← distancia (Haversine), alarma, PWM
│       ├── nmea.c        ← checksum, GGA (posición) y GSV (satélites)
│       └── stm32f0xx_*.c ← interrupciones y MSP (CubeMX)
├── Drivers/              ← HAL y CMSIS de ST (no tocar)
├── cmake/                ← toolchain de CMake
├── docs/                 ← enunciado, manual del GPS, pinout, manual de referencia
├── tests/                ← pruebas de nmea.c y geocerca.c en el PC
├── tools/
│   ├── monitor.html      ← interfaz en tiempo real (Chrome/Edge)
│   └── simular_gps.py    ← simulador por línea de comandos
├── geocerca.ioc          ← proyecto de STM32CubeMX
└── CMakeLists.txt
```

`nmea.c` y `geocerca.c` no usan HAL, por eso se pueden probar en el PC.

## Conexiones

| Desde | Hacia |
|---|---|
| GPS 28146 pin 1 GND | GND |
| GPS 28146 pin 2 VCC | +5 V |
| GPS 28146 pin 3 SIO | resistencia 1 kΩ → PA10 (D2) |
| GPS 28146 pin 4 /RAW | GND (activa NMEA a 4800 bit/s) |
| PB4 (D5) | 330 Ω → ánodo LED amarillo; cátodo a GND |
| PA8 (D7) | 330 Ω → ánodo LED rojo; cátodo a GND |
| PB3 (D3) | pulsador → GND (pull-up interno) |

El botón azul B1 de la Nucleo también guarda el origen.

## Grabar sin VS Code (arrastrar y soltar)

Al compilar se genera `build/Debug/geocerca.bin`. Con la placa conectada por USB aparece una unidad
llamada **NODE_F091RC**: arrastra `geocerca.bin` a esa unidad, espera a que el LED del ST-LINK deje de
parpadear y pulsa el botón negro (reset).

## Compilar y grabar desde VS Code

1. Abrir la carpeta `geocerca` en VS Code (con la extensión STM32Cube for VS Code).
2. Al preguntar por el preset de CMake, elegir **Debug**.
3. Conectar la Nucleo por USB y pulsar **F5** (configuración *STM32Cube: Geocerca (ST-LINK)*).
   Compila, graba y se para en `main`; pulsar continuar.

Variables útiles en el depurador: `zona.gps_valido`, `zona.origen_guardado`,
`zona.distancia_m`, `zona.fuera`, `htim3.Instance->CCR1`.

## Interfaz en tiempo real

Abre `tools/monitor.html` con **Chrome o Edge** (doble clic), pulsa **Conectar placa** y elige
*STMicroelectronics STLink Virtual COM Port*. Muestra los tres LEDs, la distancia, un mapa con el
círculo de 30 m, los satélites encontrados, una gráfica de distancia y un modo de prueba integrado.
Cierra antes cualquier otro monitor serie: el puerto solo puede usarlo un programa a la vez.

## Monitor serie (opcional)

Por el COM virtual del ST-LINK (115200 8N1) la placa envía 4 líneas por segundo:

```
GPS=1 SAT=8 HDOP=0.9 LAT=43.000134 LON=-3.000000 ORIGEN=1 LAT0=43.000000 LON0=-3.000000 D=15.0m R=30 FUERA=0 PWM=500 T=12500 VIS=8 SEN=6 RX=1 SIM=0 SRC=0
```

y una vez por segundo la lista de satélites (`SAT VIS=8 F=0 L=prn:elevación:azimut:señal,...`).

## Probar sin salir a la calle

Por ese mismo COM del ST-LINK la placa también acepta tramas NMEA, así que no hace falta ningún cable extra:

```
pip install pyserial
python tools/simular_gps.py --puerto COM5      (el COM del ST-LINK)
```

Pulsa B1 o PB3 durante los primeros 10 s. El simulador recorre 0 → 15 → 31 → 29 → 0 m y después
deja 4 s de silencio para comprobar la pérdida de señal. Cierra antes el monitor serie de VS Code,
porque el puerto no se puede abrir dos veces.

## Tests de la lógica en el PC

```
gcc -std=c11 -Wall -ICore/Inc tests/test_geocerca.c Core/Src/geocerca.c Core/Src/nmea.c -lm -o test && ./test
```

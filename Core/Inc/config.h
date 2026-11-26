/**
 * config.h - Todos los parametros ajustables del proyecto en un solo sitio.
 */
#ifndef CONFIG_H
#define CONFIG_H

/* ---- Geocerca ------------------------------------------------------------ */
#define RADIO_M              30.0   /* Radio de la zona segura en metros          */
#define HISTERESIS_M          0.0   /* 0: el rojo se apaga al volver a d <= RADIO */

/* ---- Calidad minima del GPS --------------------------------------------- */
#define GPS_TIMEOUT_MS      3000U   /* Sin posicion valida este tiempo = sin GPS  */
#define GPS_MIN_SATS           4U   /* Satelites minimos para aceptar la posicion */
#define GPS_MAX_HDOP         5.0    /* HDOP maximo para aceptar la posicion       */

/* ---- LEDs ---------------------------------------------------------------- */
#define PWM_MAX             1000U   /* CCR para 100 % (TIM3: ARR = 999)           */
#define VERDE_RAPIDO_MS      100U   /* Semiperiodo sin GPS (5 Hz)                 */
#define VERDE_LENTO_MS       500U   /* Semiperiodo listo para guardar (1 Hz)      */

/* ---- Pulsadores ---------------------------------------------------------- */
#define ANTIRREBOTE_MS        40U

/* ---- Telemetria por el ST-LINK (USART2, 115200) -------------------------- */
#define TELEMETRIA_MS        250U   /* Linea "GPS=..." 4 veces por segundo        */
#define SATELITES_MS        1000U   /* Linea "SAT ..." una vez por segundo        */
#define CANAL_VIVO_MS       2000U   /* Sin tramas validas: la fuente esta muda    */
#define CIELO_VALIDO_MS     5000U   /* Validez de la ultima lista de satelites    */

_Static_assert(RADIO_M > 0.0, "RADIO_M debe ser > 0");
_Static_assert(HISTERESIS_M >= 0.0 && HISTERESIS_M < RADIO_M,
               "Debe cumplirse 0 <= HISTERESIS_M < RADIO_M");

#endif /* CONFIG_H */

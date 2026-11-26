/**
 * nmea.h - Lectura de tramas NMEA 0183 del GPS (GGA y GSV).
 *
 * No depende de HAL: se puede compilar y probar en el PC (tests/).
 */
#ifndef NMEA_H
#define NMEA_H

#include <stdint.h>

/* Posicion valida extraida de una sentencia GGA */
typedef struct {
    double   latitud;    /* Grados decimales, sur negativo   */
    double   longitud;   /* Grados decimales, oeste negativo */
    unsigned satelites;  /* Satelites usados en la solucion  */
    double   hdop;
} PosicionGPS;

/* Satelites a la vista (sentencias GSV) */
#define GSV_MAX 16U

typedef struct {
    uint8_t  prn;          /* Numero del satelite                          */
    uint8_t  elevacion;    /* Grados sobre el horizonte (0-90)             */
    uint16_t azimut;       /* Grados desde el norte (0-359)                */
    uint8_t  snr;          /* Intensidad de senal en dB-Hz (0 = no recibe) */
} Satelite;

typedef struct {
    uint8_t  en_vista;     /* Total de satelites a la vista segun el GPS   */
    uint8_t  n;            /* Satelites guardados en sat[]                 */
    uint8_t  siguiente;    /* Numero del proximo mensaje GSV esperado      */
    Satelite sat[GSV_MAX];
} CieloGPS;

/* 1 si la linea empieza por '$' y su checksum "*HH" es correcto. No la modifica. */
int NMEA_ChecksumOK(const char *linea);

/* 1 si la linea (ya validada) es del tipo indicado, p. ej. "GGA". */
int NMEA_EsTipo(const char *linea, const char *tipo);

/* Analiza una sentencia GGA completa ("$..*HH", sin CR/LF). Modifica la cadena.
 * Devuelve  1: posicion valida (rellena *p)
 *          -1: GGA correcta pero sin posicion util (calidad, satelites, HDOP...)
 *           0: linea ignorada (otra sentencia, checksum malo, formato...) */
int NMEA_LeerGGA(char *linea, PosicionGPS *p);

/* Acumula una sentencia GSV en *acum. Al llegar el ultimo mensaje del ciclo
 * copia el resultado en *salida y devuelve 1. Modifica la cadena.
 * Devuelve 0 si la linea se ignora y 2 si es un mensaje intermedio. */
int NMEA_LeerGSV(char *linea, CieloGPS *acum, CieloGPS *salida);

#endif /* NMEA_H */

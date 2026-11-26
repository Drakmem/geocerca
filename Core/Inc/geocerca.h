/**
 * geocerca.h - Estado de la geocerca: origen, distancia, alarma y PWM.
 *
 * No depende de HAL: se puede compilar y probar en el PC (tests/).
 */
#ifndef GEOCERCA_H
#define GEOCERCA_H

#include <stdint.h>
#include "config.h"
#include "nmea.h"

typedef struct {
    PosicionGPS actual;          /* Ultima posicion valida                 */
    double   latitud_origen;
    double   longitud_origen;
    double   distancia_m;        /* Distancia al origen (ultimo calculo)   */
    uint32_t ultimo_fix_ms;      /* Tick de la ultima posicion valida      */
    uint8_t  gps_valido;         /* 1: posicion util reciente              */
    uint8_t  origen_guardado;    /* 1: origen registrado con el pulsador   */
    uint8_t  fuera;              /* 1: alarma roja (d > RADIO_M)           */
} Geocerca;

/* Distancia horizontal en metros (Haversine, R = 6 371 000 m). */
double   Geocerca_Distancia(double lat1, double lon1, double lat2, double lon2);

/* Nueva posicion valida: recalcula distancia y alarma. */
void     Geocerca_Actualizar(Geocerca *g, const PosicionGPS *p, uint32_t ahora);

/* Marca el GPS como no valido si no llega posicion en GPS_TIMEOUT_MS. */
void     Geocerca_ComprobarTiempo(Geocerca *g, uint32_t ahora);

/* Perdida inmediata de la posicion. El rojo conserva su ultimo estado. */
void     Geocerca_PerderFix(Geocerca *g);

/* Guarda la posicion actual como origen. Devuelve 0 si no hay GPS valido. */
int      Geocerca_GuardarOrigen(Geocerca *g, uint32_t ahora);

/* Valor CCR del LED amarillo: 0 .. PWM_MAX proporcional a d / RADIO_M. */
unsigned Geocerca_PWM(const Geocerca *g);

#endif /* GEOCERCA_H */

/**
 * geocerca.c - Estado de la geocerca: origen, distancia, alarma y PWM.
 */
#include "geocerca.h"

#include <math.h>

#define RADIO_TIERRA_M  6371000.0
#define GRADOS_A_RAD    0.017453292519943295   /* pi / 180 */

double Geocerca_Distancia(double lat1, double lon1, double lat2, double lon2)
{
    double sdlat = sin((lat2 - lat1) * GRADOS_A_RAD / 2.0);
    double sdlon = sin((lon2 - lon1) * GRADOS_A_RAD / 2.0);
    double a = sdlat * sdlat +
               cos(lat1 * GRADOS_A_RAD) * cos(lat2 * GRADOS_A_RAD) * sdlon * sdlon;

    if (a < 0.0) a = 0.0;            /* Proteccion frente a redondeos */
    if (a > 1.0) a = 1.0;
    return 2.0 * RADIO_TIERRA_M * atan2(sqrt(a), sqrt(1.0 - a));
}

void Geocerca_ComprobarTiempo(Geocerca *g, uint32_t ahora)
{
    /* Resta sin signo: correcta aunque el tick de 32 bits desborde */
    if ((uint32_t)(ahora - g->ultimo_fix_ms) >= GPS_TIMEOUT_MS)
        g->gps_valido = 0;
}

void Geocerca_PerderFix(Geocerca *g)
{
    g->gps_valido = 0;
}

void Geocerca_Actualizar(Geocerca *g, const PosicionGPS *p, uint32_t ahora)
{
    g->actual = *p;
    g->ultimo_fix_ms = ahora;
    g->gps_valido = 1;
    if (!g->origen_guardado) return;

    g->distancia_m = Geocerca_Distancia(g->latitud_origen, g->longitud_origen,
                                        p->latitud, p->longitud);
    if (g->distancia_m > RADIO_M)
        g->fuera = 1;
    else if (g->distancia_m <= RADIO_M - HISTERESIS_M)
        g->fuera = 0;
}

int Geocerca_GuardarOrigen(Geocerca *g, uint32_t ahora)
{
    Geocerca_ComprobarTiempo(g, ahora);
    if (!g->gps_valido) return 0;   /* Sin posicion: la pulsacion se ignora */

    g->latitud_origen  = g->actual.latitud;
    g->longitud_origen = g->actual.longitud;
    g->distancia_m     = 0.0;
    g->origen_guardado = 1;
    g->fuera           = 0;
    return 1;
}

unsigned Geocerca_PWM(const Geocerca *g)
{
    if (!g->origen_guardado || !g->gps_valido) return 0;
    double x = g->distancia_m / RADIO_M;
    if (x >= 1.0) return PWM_MAX;
    if (x <= 0.0) return 0;
    return (unsigned)(x * (double)PWM_MAX + 0.5);
}

/**
 * nmea.c - Lectura de tramas NMEA 0183 (GGA: posicion, GSV: satelites).
 */
#include "nmea.h"
#include "config.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CAMPOS 24U

static int Hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Numero decimal positivo estilo NMEA: solo digitos y como mucho un punto. */
static int Numero(const char *s, double *v)
{
    char *fin;
    unsigned puntos = 0, digitos = 0;

    if (!s || !*s) return 0;
    for (const char *c = s; *c; ++c) {
        if (*c == '.') {
            if (++puntos > 1U) return 0;
        } else if (*c >= '0' && *c <= '9') {
            ++digitos;
        } else {
            return 0;
        }
    }
    if (!digitos) return 0;
    *v = strtod(s, &fin);
    return *fin == '\0' && isfinite(*v);
}

/* Entero sin signo pequeno, solo digitos; vacio, invalido o > maximo -> 0 */
static unsigned Entero(const char *s, unsigned maximo)
{
    unsigned v = 0;
    if (!s || !*s) return 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return 0;
        v = v * 10U + (unsigned)(*s - '0');
        if (v > maximo) return 0;
    }
    return v;
}

/* NMEA ddmm.mmmm / dddmm.mmmm + hemisferio -> grados decimales con signo */
static int Coordenada(const char *s, const char *hem, int es_latitud, double *out)
{
    double bruto;
    if (!Numero(s, &bruto) || strlen(hem) != 1U) return 0;
    if (bruto > 18000.0) return 0;

    unsigned grados  = (unsigned)(bruto / 100.0);
    double   minutos = bruto - 100.0 * grados;
    unsigned limite  = es_latitud ? 90U : 180U;

    if (minutos >= 60.0 || grados > limite ||
        (grados == limite && minutos != 0.0)) return 0;
    if (es_latitud ? (hem[0] != 'N' && hem[0] != 'S')
                   : (hem[0] != 'E' && hem[0] != 'W')) return 0;

    *out = grados + minutos / 60.0;
    if (hem[0] == 'S' || hem[0] == 'W') *out = -*out;
    return 1;
}

int NMEA_ChecksumOK(const char *linea)
{
    const char *asterisco;
    unsigned char suma = 0;

    if (!linea || linea[0] != '$') return 0;
    asterisco = strchr(linea, '*');
    if (!asterisco || strlen(asterisco) != 3U) return 0;
    int h = Hex(asterisco[1]), l = Hex(asterisco[2]);
    if (h < 0 || l < 0) return 0;
    for (const char *c = linea + 1; c < asterisco; ++c) suma ^= (unsigned char)*c;
    return suma == (unsigned char)((h << 4) | l);
}

int NMEA_EsTipo(const char *linea, const char *tipo)
{
    /* "$" + talker de 2 letras (GP, GN, GL...) + tipo de 3 letras + ',' o '*' */
    return linea && strlen(linea) >= 7U && strncmp(linea + 3, tipo, 3) == 0 &&
           (linea[6] == ',' || linea[6] == '*');
}

/* Comprueba el checksum y separa por comas conservando los campos vacios.
 * Devuelve el numero de campos (campo[0] = "GPGGA"...) o 0 si no es valida. */
static unsigned Separar(char *linea, char **campo)
{
    unsigned n = 0;

    if (!NMEA_ChecksumOK(linea)) return 0;
    *strchr(linea, '*') = '\0';
    campo[n++] = linea + 1;
    for (char *c = linea + 1; *c; ++c) {
        if (*c == ',') {
            *c = '\0';
            if (n >= MAX_CAMPOS) return 0;
            campo[n++] = c + 1;
        }
    }
    return n;
}

int NMEA_LeerGGA(char *linea, PosicionGPS *p)
{
    char *campo[MAX_CAMPOS];
    double calidad, sats, hdop;
    PosicionGPS nueva;

    if (!p || !NMEA_EsTipo(linea, "GGA")) return 0;
    unsigned n = Separar(linea, campo);
    if (n == 0U || strlen(campo[0]) != 5U) return 0;
    if (n < 10U) return -1;

    /* Calidad 1 (GPS) o 2 (DGPS). Se excluye 0 (sin fix) y 6 (estimado). */
    if (!Numero(campo[6], &calidad) ||
        (calidad != 1.0 && calidad != 2.0)) return -1;
    if (!Numero(campo[7], &sats) || sats < GPS_MIN_SATS ||
        sats > 99.0 || floor(sats) != sats) return -1;
    if (!Numero(campo[8], &hdop) || hdop <= 0.0 || hdop > GPS_MAX_HDOP) return -1;
    if (!Coordenada(campo[2], campo[3], 1, &nueva.latitud) ||
        !Coordenada(campo[4], campo[5], 0, &nueva.longitud)) return -1;

    nueva.satelites = (unsigned)sats;
    nueva.hdop = hdop;
    *p = nueva;
    return 1;
}

int NMEA_LeerGSV(char *linea, CieloGPS *acum, CieloGPS *salida)
{
    char *campo[MAX_CAMPOS];

    if (!acum || !salida || !NMEA_EsTipo(linea, "GSV")) return 0;
    unsigned n = Separar(linea, campo);
    if (n < 4U || strlen(campo[0]) != 5U) return 0;

    unsigned total   = Entero(campo[1], 9U);
    unsigned mensaje = Entero(campo[2], 9U);
    unsigned vista   = Entero(campo[3], 99U);
    if (total == 0U || mensaje == 0U || mensaje > total) return 0;

    if (mensaje == 1U) {
        acum->n = 0;
        acum->en_vista = (uint8_t)vista;
    } else if (mensaje != acum->siguiente) {
        acum->siguiente = 0;          /* Se perdio un mensaje: esperar al 1 */
        return 0;
    }
    acum->siguiente = (uint8_t)(mensaje + 1U);

    /* Hasta 4 bloques por mensaje: PRN, elevacion, azimut, SNR */
    for (unsigned i = 4; i < n; i += 4U) {
        unsigned prn = Entero(campo[i], 255U);
        if (prn == 0U || acum->n >= GSV_MAX) continue;
        Satelite *s = &acum->sat[acum->n++];
        s->prn       = (uint8_t)prn;
        s->elevacion = (uint8_t)(i + 1U < n ? Entero(campo[i + 1U], 90U) : 0U);
        s->azimut    = (uint16_t)(i + 2U < n ? Entero(campo[i + 2U], 359U) : 0U);
        s->snr       = (uint8_t)(i + 3U < n ? Entero(campo[i + 3U], 99U) : 0U);
    }

    if (mensaje == total) {
        *salida = *acum;
        acum->siguiente = 0;
        return 1;
    }
    return 2;
}

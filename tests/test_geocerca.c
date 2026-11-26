/*
 * Pruebas de la logica de geocerca en el PC (no se compila para el micro).
 *   gcc -std=c11 -Wall -Wextra -I../Core/Inc test_geocerca.c ../Core/Src/geocerca.c -lm -o test
 */
#include "geocerca.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Construye "$cuerpo*HH" con el checksum correcto y lo analiza */
static int leer(const char *cuerpo, PosicionGPS *p)
{
    char s[220];
    unsigned suma = 0;
    for (const char *c = cuerpo; *c; ++c) suma ^= (unsigned char)*c;
    snprintf(s, sizeof(s), "$%s*%02X", cuerpo, suma);
    return NMEA_LeerGGA(s, p);
}

int main(void)
{
    PosicionGPS p;
    const double m_por_grado = 111194.92664455874; /* 1 grado de latitud */

    /* --- Parser NMEA --------------------------------------------------- */
    char ejemplo[] = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
    assert(NMEA_LeerGGA(ejemplo, &p) == 1);
    assert(fabs(p.latitud - 48.1173) < 1e-9);
    assert(fabs(p.longitud - 11.5166666667) < 1e-9);
    assert(p.satelites == 8 && fabs(p.hdop - 0.9) < 1e-9);

    char corrupta[] = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00";
    assert(NMEA_LeerGGA(corrupta, &p) == 0);

    assert(leer("GNGGA,123519,4807.038,S,01131.000,W,1,08,0.9,0,M,0,M,,", &p) == 1);
    assert(p.latitud < 0 && p.longitud < 0);
    assert(leer("GPGGA,123519,,,,,0,00,99.9,0,M,0,M,,", &p) == -1);          /* sin fix   */
    assert(leer("GPGGA,123519,4807.038,N,01131.000,E,1,03,0.9,0,M,0,M,,", &p) == -1); /* 3 sats */
    assert(leer("GPGGA,123519,4807.038,N,01131.000,E,1,08,6.0,0,M,0,M,,", &p) == -1); /* HDOP 6 */
    assert(leer("GPGGA,123519,4807.038,N,01131.000,E,6,08,0.9,0,M,0,M,,", &p) == -1); /* estimado */
    assert(leer("GPGGA,123519,9001.000,N,01131.000,E,1,08,0.9,0,M,0,M,,", &p) == -1);
    assert(leer("GPGGA,123519,4860.000,N,01131.000,E,1,08,0.9,0,M,0,M,,", &p) == -1);
    assert(leer("GPGGA,123519,4807.038,N,18131.000,E,1,08,0.9,0,M,0,M,,", &p) == -1);
    assert(leer("GPGGA,123519,4807.038,X,01131.000,E,1,08,0.9,0,M,0,M,,", &p) == -1);
    assert(leer("GPGGA,123519,99999999999999999999,N,01131.000,E,1,08,0.9,0,M,0,M,,", &p) == -1);
    assert(leer("GPRMC,123519,A,4807.038,N,01131.000,E,0,0,160126,,,A", &p) == 0);
    char sin_dolar[] = "GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
    assert(NMEA_LeerGGA(sin_dolar, &p) == 0);

    /* --- Satelites a la vista (GSV) ------------------------------------ */
    {
        CieloGPS acum, cielo;
        memset(&acum, 0, sizeof(acum));
        memset(&cielo, 0, sizeof(cielo));
        char s[220];

        /* Ciclo de 2 mensajes con 6 satelites; uno sin senal (SNR vacio) */
        char gsv1[] = "GPGSV,2,1,06,02,45,120,38,05,30,045,25,07,10,300,,12,60,200,41";
        char gsv2[] = "GPGSV,2,2,06,15,05,010,12,19,80,090,44";
        unsigned suma = 0;
        for (const char *c = gsv1; *c; ++c) suma ^= (unsigned char)*c;
        snprintf(s, sizeof(s), "$%s*%02X", gsv1, suma);
        assert(NMEA_LeerGSV(s, &acum, &cielo) == 2);
        assert(cielo.n == 0);                           /* aun no se publica */
        suma = 0;
        for (const char *c = gsv2; *c; ++c) suma ^= (unsigned char)*c;
        snprintf(s, sizeof(s), "$%s*%02X", gsv2, suma);
        assert(NMEA_LeerGSV(s, &acum, &cielo) == 1);
        assert(cielo.en_vista == 6 && cielo.n == 6);
        assert(cielo.sat[0].prn == 2 && cielo.sat[0].elevacion == 45 &&
               cielo.sat[0].azimut == 120 && cielo.sat[0].snr == 38);
        assert(cielo.sat[2].prn == 7 && cielo.sat[2].snr == 0);
        assert(cielo.sat[5].prn == 19 && cielo.sat[5].snr == 44);

        /* Mensaje 2 sin el 1: se ignora */
        snprintf(s, sizeof(s), "$%s*%02X", gsv2, suma);
        assert(NMEA_LeerGSV(s, &acum, &cielo) == 0);

        /* Sin satelites, tal como lo envia el 28146 al arrancar */
        char vacio[] = "$GPGSV,1,1,00,,,,,,,,,,,,,,,,*79";
        assert(NMEA_ChecksumOK(vacio));
        assert(NMEA_LeerGSV(vacio, &acum, &cielo) == 1);
        assert(cielo.en_vista == 0 && cielo.n == 0);

        /* Checksum incorrecto */
        char malo[] = "$GPGSV,1,1,00,,,,,,,,,,,,,,,,*00";
        assert(!NMEA_ChecksumOK(malo));
        assert(NMEA_LeerGSV(malo, &acum, &cielo) == 0);
    }

    /* --- Distancia ------------------------------------------------------ */
    assert(Geocerca_Distancia(43.0, -3.0, 43.0, -3.0) == 0);
    assert(fabs(Geocerca_Distancia(0, 0, 0, 1) - 111194.9266) < 0.01);
    assert(fabs(Geocerca_Distancia(0, 179.999, 0, -179.999) - 222.38985) < 0.01);
    assert(isfinite(Geocerca_Distancia(0, 0, 0, 180)));
    assert(fabs(Geocerca_Distancia(43.0, -3.0, 43.0 + 30.0 / m_por_grado, -3.0) - 30.0) < 1e-6);

    /* --- Maquina de estados --------------------------------------------- */
    Geocerca g;
    memset(&g, 0, sizeof(g));
    assert(!Geocerca_GuardarOrigen(&g, 0));            /* sin GPS: se ignora */
    assert(!g.origen_guardado && Geocerca_PWM(&g) == 0 && !g.fuera);

    p = (PosicionGPS){43.0, -3.0, 8, 0.9};
    Geocerca_Actualizar(&g, &p, 100);
    assert(g.gps_valido && !g.origen_guardado && Geocerca_PWM(&g) == 0);
    assert(Geocerca_GuardarOrigen(&g, 100));
    assert(g.origen_guardado && !g.fuera && Geocerca_PWM(&g) == 0);

    p.latitud = 43.0 + 15.0 / m_por_grado;             /* 15 m -> 50 % */
    Geocerca_Actualizar(&g, &p, 200);
    assert(!g.fuera && Geocerca_PWM(&g) == 500);

    p.latitud = 43.0 + 20.0 / m_por_grado;             /* 20 m: dentro */
    Geocerca_Actualizar(&g, &p, 250);
    assert(!g.fuera && Geocerca_PWM(&g) == 667);

    p.latitud = 43.0 + 31.0 / m_por_grado;             /* 31 m: fuera */
    Geocerca_Actualizar(&g, &p, 300);
    assert(g.fuera && Geocerca_PWM(&g) == PWM_MAX);

    /* Perdida de senal por timeout: amarillo 0, rojo conserva */
    Geocerca_ComprobarTiempo(&g, 3299);
    assert(g.gps_valido);
    Geocerca_ComprobarTiempo(&g, 3300);
    assert(!g.gps_valido && g.fuera && Geocerca_PWM(&g) == 0);
    assert(!Geocerca_GuardarOrigen(&g, 3300));          /* pulsar sin fix */
    assert(g.origen_guardado);

    /* Perdida inmediata (GGA sin fix de la misma fuente) */
    p.latitud = 43.0 + 40.0 / m_por_grado;
    Geocerca_Actualizar(&g, &p, 3350);
    assert(g.gps_valido && g.fuera);
    Geocerca_PerderFix(&g);
    assert(!g.gps_valido && g.fuera && Geocerca_PWM(&g) == 0);

    /* Vuelve la senal ya dentro: el rojo se apaga (exactamente en 30 m tambien) */
    p.latitud = 43.0 + 29.0 / m_por_grado;
    Geocerca_Actualizar(&g, &p, 3400);
    assert(g.gps_valido && !g.fuera);
    p.latitud = 43.0 + 31.0 / m_por_grado;
    Geocerca_Actualizar(&g, &p, 3500);
    assert(g.fuera);
    g.distancia_m = 0;                                  /* forzar 30,0 m exactos */
    g.latitud_origen = 43.0; g.longitud_origen = -3.0;
    p.latitud = 43.0 + 29.9999999 / m_por_grado;
    Geocerca_Actualizar(&g, &p, 3600);
    assert(!g.fuera && Geocerca_PWM(&g) == PWM_MAX);

    /* Nueva pulsacion con senal: nuevo origen, distancia 0, alarma apagada */
    assert(Geocerca_GuardarOrigen(&g, 3600));
    assert(g.distancia_m == 0 && !g.fuera && Geocerca_PWM(&g) == 0);

    /* Desbordamiento del tick de 32 bits */
    Geocerca_Actualizar(&g, &p, UINT32_MAX - 500U);
    Geocerca_ComprobarTiempo(&g, 499);
    assert(g.gps_valido);
    Geocerca_ComprobarTiempo(&g, 2499);
    assert(!g.gps_valido);

    puts("OK: parser, checksum, coordenadas, distancia, PWM, alarma, timeout, origen y desbordamiento del tick.");
    return 0;
}

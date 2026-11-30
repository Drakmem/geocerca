/**
 * app.c - Aplicacion de la geocerca sobre el hardware de la NUCLEO-F091RC.
 *
 * Flujo:
 *   ISR UART  -> cola circular por canal (un byte por interrupcion)
 *   ISR EXTI  -> marca el pulsador como pendiente de antirrebote
 *   Bucle     -> arma lineas NMEA, actualiza la geocerca, pulsadores,
 *                LEDs y telemetria; despues duerme hasta la siguiente IRQ.
 */
#include "app.h"
#include "main.h"
#include "config.h"
#include "geocerca.h"
#include "nmea.h"

#include <stdio.h>
#include <string.h>

extern UART_HandleTypeDef huart1;   /* GPS                         */
extern UART_HandleTypeDef huart2;   /* ST-LINK: PC                 */
extern TIM_HandleTypeDef  htim3;    /* PWM del LED amarillo        */

/* ========================================================================= */
/* Tipos                                                                     */
/* ========================================================================= */

#define LINEA_TAM       100U          /* Una trama NMEA mide como mucho 82    */
#define FUENTE_NINGUNA  0xFFU

enum { CANAL_GPS = 0, CANAL_PC = 1, NUM_CANALES };

/* Recepcion NMEA de una UART. La cola usa indices de 8 bits sobre 256
 * posiciones: el desbordamiento natural del indice hace de modulo y su
 * lectura/escritura es atomica, sin necesidad de secciones criticas. */
typedef struct {
  UART_HandleTypeDef *huart;
  IRQn_Type           irq;
  uint8_t             byte;            /* Destino de HAL_UART_Receive_IT    */
  volatile uint8_t    cola[256];
  volatile uint8_t    escribir;        /* Solo lo modifica la ISR           */
  volatile uint8_t    leer;            /* Solo lo modifica el bucle         */
  volatile uint8_t    error;           /* Cola llena o error de UART        */
  uint8_t             recogiendo;      /* Dentro de una linea "$..."        */
  uint8_t             longitud;
  char                linea[LINEA_TAM];
  uint8_t             activo;          /* Ha llegado alguna trama valida    */
  uint32_t            ultima_trama_ms;
  CieloGPS            gsv;             /* Ciclo GSV en construccion         */
} CanalNMEA;

/* Pulsador activo a nivel bajo con antirrebote por tiempo */
typedef struct {
  GPIO_TypeDef      *puerto;
  uint16_t           pin;
  volatile uint8_t   pendiente;
  volatile uint32_t  cambio_ms;
  GPIO_PinState      estable;
} Boton;

/* ========================================================================= */
/* Estado                                                                    */
/* ========================================================================= */

Geocerca zona;                                     /* Visible en el depurador */

static CanalNMEA canal[NUM_CANALES] = {
  [CANAL_GPS] = { .huart = &huart1, .irq = USART1_IRQn },
  [CANAL_PC]  = { .huart = &huart2, .irq = USART2_IRQn },
};

static Boton boton[] = {
  { .puerto = BOTON_GPIO_Port, .pin = BOTON_Pin, .estable = GPIO_PIN_SET },
  { .puerto = B1_GPIO_Port,    .pin = B1_Pin,    .estable = GPIO_PIN_SET },
};
#define NUM_BOTONES (sizeof(boton) / sizeof(boton[0]))

static uint8_t  fuente_fix = FUENTE_NINGUNA;      /* Canal del ultimo fix     */
static uint8_t  fuente_origen = FUENTE_NINGUNA;   /* Canal del fix del origen */
static uint8_t  pc_vivo_antes = 0;                /* Simulador activo antes   */
static CieloGPS cielo;                            /* Ultima lista de satelites*/
static uint32_t cielo_ms;
static uint8_t  cielo_fuente = FUENTE_NINGUNA;

static char tx_linea[280];                        /* Buffer de Transmit_IT    */

/* ========================================================================= */
/* Recepcion NMEA                                                            */
/* ========================================================================= */

static void Canal_Iniciar(CanalNMEA *c)
{
  if (HAL_UART_Receive_IT(c->huart, &c->byte, 1) != HAL_OK)
  {
    c->error = 1;
  }
}

/* Tras cola llena o error electrico: descartar la linea parcial y rearmar. */
static void Canal_Recuperar(CanalNMEA *c)
{
  HAL_NVIC_DisableIRQ(c->irq);
  (void)HAL_UART_AbortReceive(c->huart);
  __HAL_UART_CLEAR_FLAG(c->huart, UART_CLEAR_OREF | UART_CLEAR_NEF |
                                  UART_CLEAR_FEF | UART_CLEAR_PEF);
  c->leer = c->escribir = 0;
  c->recogiendo = 0;
  c->error = 0;
  Canal_Iniciar(c);
  HAL_NVIC_EnableIRQ(c->irq);
}

static uint8_t Canal_Vivo(const CanalNMEA *c, uint32_t ahora)
{
  return c->activo && (uint32_t)(ahora - c->ultima_trama_ms) < CANAL_VIVO_MS;
}

/* Interpreta una linea completa y con checksum correcto */
static void Canal_Linea(CanalNMEA *c, uint8_t indice, uint32_t ahora)
{
  if (NMEA_EsTipo(c->linea, "GSV"))
  {
    CieloGPS nuevo;
    /* Mientras el simulador (PC) envie satelites, su lista tiene prioridad */
    uint8_t pc_activo = cielo_fuente == CANAL_PC &&
                        (uint32_t)(ahora - cielo_ms) < CANAL_VIVO_MS;
    if (NMEA_LeerGSV(c->linea, &c->gsv, &nuevo) == 1 &&
        (indice == CANAL_PC || !pc_activo))
    {
      cielo = nuevo;
      cielo_ms = ahora;
      cielo_fuente = indice;
    }
    return;
  }

  /* Mientras el simulador (PC) este activo, el GPS real no mezcla posiciones con el */
  if (indice == CANAL_GPS && Canal_Vivo(&canal[CANAL_PC], ahora))
  {
    return;
  }

  PosicionGPS p;
  int r = NMEA_LeerGGA(c->linea, &p);
  if (r == 1)
  {
    Geocerca_Actualizar(&zona, &p, ahora);
    fuente_fix = indice;
  }
  else if (r == -1 && fuente_fix == indice)
  {
    Geocerca_PerderFix(&zona);       /* La misma fuente ya no tiene posicion */
  }
}

/* Vacia la cola: arma lineas "$...\n" y las interpreta */
static void Canal_Procesar(CanalNMEA *c, uint8_t indice)
{
  while (c->leer != c->escribir)
  {
    char ch = (char)c->cola[c->leer];
    c->leer++;                                    /* Desborda solo: 255 -> 0 */

    if (ch == '$')
    {
      c->longitud = 0;
      c->recogiendo = 1;
    }
    if (!c->recogiendo || ch == '\r')
    {
      continue;
    }
    if (ch != '\n')
    {
      if (c->longitud < LINEA_TAM - 1U)
      {
        c->linea[c->longitud++] = ch;
      }
      else
      {
        c->recogiendo = 0;                        /* Demasiado larga         */
      }
      continue;
    }

    c->linea[c->longitud] = '\0';
    c->recogiendo = 0;
    if (NMEA_ChecksumOK(c->linea))
    {
      uint32_t ahora = HAL_GetTick();
      c->activo = 1;
      c->ultima_trama_ms = ahora;
      Canal_Linea(c, indice, ahora);
    }
  }
}

/* ========================================================================= */
/* Pulsadores                                                                */
/* ========================================================================= */

static void ProcesarBotones(void)
{
  for (unsigned i = 0; i < NUM_BOTONES; ++i)
  {
    Boton *b = &boton[i];
    if (!b->pendiente) continue;

    uint8_t pulsacion = 0;
    uint32_t primask = __get_PRIMASK();
    __disable_irq();                 /* Consumir el evento y leer el nivel juntos */
    uint32_t ahora = HAL_GetTick();
    if ((uint32_t)(ahora - b->cambio_ms) >= ANTIRREBOTE_MS)
    {
      b->pendiente = 0;
      GPIO_PinState nivel = HAL_GPIO_ReadPin(b->puerto, b->pin);
      if (nivel != b->estable)
      {
        b->estable = nivel;
        pulsacion = (nivel == GPIO_PIN_RESET);
      }
    }
    __set_PRIMASK(primask);

    if (pulsacion && Geocerca_GuardarOrigen(&zona, ahora))
    {
      fuente_origen = fuente_fix;
    }
  }
}

/* ========================================================================= */
/* LEDs                                                                      */
/* ========================================================================= */

static void ActualizarLEDs(uint32_t ahora)
{
  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, Geocerca_PWM(&zona));

  HAL_GPIO_WritePin(LED_ROJO_GPIO_Port, LED_ROJO_Pin,
                    zona.fuera ? GPIO_PIN_SET : GPIO_PIN_RESET);

  uint8_t verde = !zona.gps_valido      ? (uint8_t)((ahora / VERDE_RAPIDO_MS) & 1U)
                : !zona.origen_guardado ? (uint8_t)((ahora / VERDE_LENTO_MS) & 1U)
                : 1U;
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, verde ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* ========================================================================= */
/* Telemetria (la lee tools/monitor.html)                                    */
/* ========================================================================= */

/* Grados con 6 decimales sin necesitar printf de coma flotante */
static void FormatearGrados(char *s, size_t n, double v)
{
  long micro = (long)(v * 1000000.0 + (v >= 0.0 ? 0.5 : -0.5));
  const char *signo = (micro < 0) ? "-" : "";
  if (micro < 0) micro = -micro;
  (void)snprintf(s, n, "%s%ld.%06ld", signo, micro / 1000000L, micro % 1000000L);
}

static uint8_t CieloValido(uint32_t ahora)
{
  return cielo_fuente != FUENTE_NINGUNA && (uint32_t)(ahora - cielo_ms) < CIELO_VALIDO_MS;
}

/* "SAT VIS=n F=f L=prn:elev:azim:snr,..." */
static int FormatearSatelites(uint32_t ahora)
{
  uint8_t valido = CieloValido(ahora);
  unsigned n = valido ? cielo.n : 0U;
  int pos = snprintf(tx_linea, sizeof(tx_linea), "SAT VIS=%u F=%u L=",
                     valido ? cielo.en_vista : 0U, (unsigned)cielo_fuente);

  for (unsigned i = 0; i < n && pos > 0 && pos < (int)sizeof(tx_linea) - 20; ++i)
  {
    const Satelite *s = &cielo.sat[i];
    pos += snprintf(tx_linea + pos, sizeof(tx_linea) - (size_t)pos, "%s%u:%u:%u:%u",
                    i ? "," : "", s->prn, s->elevacion, s->azimut, s->snr);
  }
  if (pos > 0 && pos < (int)sizeof(tx_linea) - 2)
  {
    tx_linea[pos++] = '\r';
    tx_linea[pos++] = '\n';
  }
  return pos;
}

/* "GPS=1 SAT=8 ... PWM=500 T=12500 VIS=8 SEN=8 RX=1 SIM=0 SRC=0" */
static int FormatearEstado(uint32_t ahora)
{
  char lat[16], lon[16], lat0[16], lon0[16];
  unsigned vista = 0, con_senal = 0;

  if (CieloValido(ahora))
  {
    vista = cielo.en_vista;
    for (unsigned i = 0; i < cielo.n; ++i)
    {
      con_senal += (cielo.sat[i].snr > 0U);
    }
  }
  FormatearGrados(lat,  sizeof(lat),  zona.actual.latitud);
  FormatearGrados(lon,  sizeof(lon),  zona.actual.longitud);
  FormatearGrados(lat0, sizeof(lat0), zona.latitud_origen);
  FormatearGrados(lon0, sizeof(lon0), zona.longitud_origen);
  unsigned d_dm   = (unsigned)(zona.distancia_m * 10.0 + 0.5);    /* decimetros */
  unsigned hdop_d = (unsigned)(zona.actual.hdop * 10.0 + 0.5);

  int n = snprintf(tx_linea, sizeof(tx_linea),
                   "GPS=%u SAT=%u HDOP=%u.%u LAT=%s LON=%s ORIGEN=%u LAT0=%s LON0=%s "
                   "D=%u.%um R=%u FUERA=%u PWM=%u T=%lu VIS=%u SEN=%u RX=%u SIM=%u SRC=%u\r\n",
                   zona.gps_valido, zona.actual.satelites, hdop_d / 10U, hdop_d % 10U,
                   lat, lon, zona.origen_guardado, lat0, lon0,
                   d_dm / 10U, d_dm % 10U, (unsigned)(RADIO_M + 0.5),
                   zona.fuera, Geocerca_PWM(&zona), (unsigned long)ahora,
                   vista, con_senal,
                   Canal_Vivo(&canal[CANAL_GPS], ahora), Canal_Vivo(&canal[CANAL_PC], ahora),
                   (unsigned)fuente_fix);
  return (n >= (int)sizeof(tx_linea)) ? (int)sizeof(tx_linea) - 1 : n;
}

static void EnviarTelemetria(uint32_t ahora)
{
  static uint32_t ultimo = 0, ultimo_sat = 0;
  int n = 0;

  if (huart2.gState != HAL_UART_STATE_READY) return;   /* Envio anterior en curso */

  if ((uint32_t)(ahora - ultimo_sat) >= SATELITES_MS)
  {
    ultimo_sat = ahora;
    n = FormatearSatelites(ahora);
  }
  else if ((uint32_t)(ahora - ultimo) >= TELEMETRIA_MS)
  {
    ultimo = ahora;
    n = FormatearEstado(ahora);
  }
  if (n > 0)
  {
    (void)HAL_UART_Transmit_IT(&huart2, (uint8_t *)tx_linea, (uint16_t)n);
  }
}

/* Al terminar la simulacion se borra todo lo que vino de ella, para que no se
 * muestren como reales una posicion, un origen o una alarma inventados. */
static void OlvidarSimulacion(uint32_t ahora)
{
  uint8_t pc_vivo = Canal_Vivo(&canal[CANAL_PC], ahora);

  if (pc_vivo_antes && !pc_vivo)
  {
    if (fuente_fix == CANAL_PC)
    {
      Geocerca_PerderFix(&zona);
      memset(&zona.actual, 0, sizeof(zona.actual));
      zona.distancia_m = 0.0;
      zona.fuera = 0;
      fuente_fix = FUENTE_NINGUNA;
    }
    if (fuente_origen == CANAL_PC)
    {
      zona.origen_guardado = 0;
      zona.latitud_origen = zona.longitud_origen = 0.0;
      zona.distancia_m = 0.0;
      zona.fuera = 0;
      fuente_origen = FUENTE_NINGUNA;
    }
  }
  pc_vivo_antes = pc_vivo;
}

/* ========================================================================= */
/* API                                                                       */
/* ========================================================================= */

void App_Iniciar(void)
{
  if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  for (unsigned i = 0; i < NUM_CANALES; ++i)
  {
    Canal_Iniciar(&canal[i]);
  }
}

void App_Ejecutar(void)
{
  for (uint8_t i = 0; i < NUM_CANALES; ++i)
  {
    if (canal[i].error)
    {
      Canal_Recuperar(&canal[i]);
      if (fuente_fix == i)
      {
        Geocerca_PerderFix(&zona);
      }
    }
    Canal_Procesar(&canal[i], i);
  }

  uint32_t ahora = HAL_GetTick();
  OlvidarSimulacion(ahora);
  Geocerca_ComprobarTiempo(&zona, ahora);
  ProcesarBotones();
  ActualizarLEDs(ahora);
  EnviarTelemetria(ahora);

  /* Dormir hasta la siguiente interrupcion (UART, EXTI o SysTick cada 1 ms).
   * El nucleo se para pero los perifericos siguen: ahorra bateria. */
  __WFI();
}

/* ========================================================================= */
/* Callbacks de HAL (se ejecutan dentro de las interrupciones)               */
/* ========================================================================= */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  for (unsigned i = 0; i < NUM_CANALES; ++i)
  {
    CanalNMEA *c = &canal[i];
    if (huart != c->huart) continue;

    uint8_t siguiente = (uint8_t)(c->escribir + 1U);
    if (siguiente == c->leer)
    {
      c->error = 1;                                   /* Cola llena */
    }
    else
    {
      c->cola[c->escribir] = c->byte;
      __DMB();                                        /* Dato antes que indice */
      c->escribir = siguiente;
    }
    if (HAL_UART_Receive_IT(huart, &c->byte, 1) != HAL_OK)
    {
      c->error = 1;
    }
    return;
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  for (unsigned i = 0; i < NUM_CANALES; ++i)
  {
    if (huart == canal[i].huart)
    {
      canal[i].error = 1;
    }
  }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  for (unsigned i = 0; i < NUM_BOTONES; ++i)
  {
    if (GPIO_Pin == boton[i].pin)
    {
      boton[i].cambio_ms = HAL_GetTick();
      boton[i].pendiente = 1;
    }
  }
}

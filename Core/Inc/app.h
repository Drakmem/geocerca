/**
 * app.h - Aplicacion de la geocerca sobre el hardware de la NUCLEO-F091RC.
 *
 *   GPS        USART1 RX  PA10 (4800 8N1, NMEA)
 *   PC         USART2     PA2/PA3 por el ST-LINK (115200): telemetria + simulador
 *   Amarillo   PB4  TIM3_CH1 PWM 1 kHz  (brillo = distancia / radio)
 *   Rojo       PA8  alarma (d > radio)
 *   Verde      PA5  LD2 (rapido = sin GPS, lento = listo, fijo = origen guardado)
 *   Pulsadores PB3 (externo) y PC13 (B1, azul): guardar origen
 */
#ifndef APP_H
#define APP_H

/* Arranca el PWM y la recepcion de las UART. Llamar tras las MX_..._Init(). */
void App_Iniciar(void);

/* Una vuelta del bucle principal. No bloquea; duerme hasta la siguiente
 * interrupcion (como mucho 1 ms, SysTick). */
void App_Ejecutar(void);

#endif /* APP_H */

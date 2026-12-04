/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "Statechart.h"
#include "Statechart_required.h"
#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart4;

/* USER CODE BEGIN PV */
static Statechart horno;

/* Servicio temporal: el modelo usa como máximo 1 time event simultáneo */
static struct {
    sc_eventid evid;
    uint32_t   inicio;
    uint32_t   duracion;
    sc_boolean periodico;
    sc_boolean activo;
} tmr;

/* Copia de las salidas para mirarla en el depurador (Live Expressions) */
static volatile struct {
    sc_boolean mw, gr, ind_mw, ind_gr, aviso;
} obs;

#define ANTIRREBOTE_MS 20u

typedef struct {
    GPIO_TypeDef *port;
    uint16_t      pin;
    GPIO_PinState nivel_activo;
    uint8_t       estable;       /* último nivel válido (1 = activo) */
    uint8_t       leido;         /* última lectura cruda */
    uint32_t      t_cambio;      /* instante del último cambio crudo */
} EntradaDigital;

/* Pulsadores de la ExpBoard: activos en bajo (pull-up externa) */
static EntradaDigital sw_start  = { SW1_GPIO_Port, SW1_Pin, GPIO_PIN_RESET, 0, 0, 0 };
static EntradaDigital sw_modo   = { SW2_GPIO_Port, SW2_Pin, GPIO_PIN_RESET, 0, 0, 0 };
#ifdef SW3_Pin
static EntradaDigital sw_puerta = { SW3_GPIO_Port, SW3_Pin, GPIO_PIN_RESET, 0, 0, 0 };
#endif

static uint8_t          rx_byte;      /* buffer de recepción UART */
static volatile uint8_t rx_cmd = 0;   /* comando pendiente (0 = ninguno) */

/* --- Transmisión UART no bloqueante (buffer circular + interrupción) --- */
#define TX_BUF_SIZE 512u
static uint8_t           tx_buf[TX_BUF_SIZE];
static volatile uint16_t tx_head = 0;      /* próxima posición a escribir   */
static volatile uint16_t tx_tail = 0;      /* próxima posición a transmitir */
static volatile uint16_t tx_len_en_curso = 0;
static volatile uint8_t  tx_ocupada = 0;
static volatile uint32_t tx_descartados = 0;  /* bytes perdidos por buffer lleno */

/* --- Desafío 3: diagnóstico periódico --- */
#define PERIODO_DIAG_LENTO_MS  5000u
#define PERIODO_DIAG_RAPIDO_MS  100u
static uint32_t periodo_diag_ms = PERIODO_DIAG_LENTO_MS;
static uint32_t diag_enviados   = 0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_UART4_Init(void);
/* USER CODE BEGIN PFP */
static const char *nombre_operacion(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void statechart_set_timer(Statechart* handle, const sc_eventid evid,
                          const sc_time time_ms, const sc_boolean periodic)
{
    (void)handle;
    tmr.evid      = evid;
    tmr.inicio    = HAL_GetTick();
    tmr.duracion  = (uint32_t)time_ms;
    tmr.periodico = periodic;
    tmr.activo    = bool_true;
}

void statechart_unset_timer(Statechart* handle, const sc_eventid evid)
{
    (void)handle;
    if (tmr.activo && tmr.evid == evid) {
        tmr.activo = bool_false;          /* cancelación: no se notificará */
    }
}

/* Se llama en cada vuelta del Super Loop (nunca desde una ISR) */
static void servicio_temporal(void)
{
    /* La resta en uint32_t funciona bien aunque HAL_GetTick() desborde */
    if (tmr.activo && (uint32_t)(HAL_GetTick() - tmr.inicio) >= tmr.duracion) {
        if (tmr.periodico) {
            tmr.inicio += tmr.duracion;
        } else {
            tmr.activo = bool_false;      /* desactivar ANTES de notificar */
        }
        statechart_raise_time_event(&horno, tmr.evid);
    }
}

static void observar_salidas(void)
{
    obs.mw     = statechartIface_get_microondas_activo(&horno);
    obs.gr     = statechartIface_get_grill_activo(&horno);
    obs.ind_mw = statechartIface_get_indicador_microondas(&horno);
    obs.ind_gr = statechartIface_get_indicador_grill(&horno);
    obs.aviso  = statechartIface_get_aviso_activo(&horno);
}

/* Antirrebote: devuelve +1 al pasar establemente a activo, -1 al pasar
   a inactivo, 0 si no hubo cambio válido. Sirve para pulsadores y llaves. */
static int8_t detectar_flanco(EntradaDigital *e)
{
    uint8_t  lectura = (HAL_GPIO_ReadPin(e->port, e->pin) == e->nivel_activo);
    uint32_t ahora   = HAL_GetTick();

    if (lectura != e->leido) {                 /* hubo rebote o cambio: reiniciar */
        e->leido    = lectura;
        e->t_cambio = ahora;
    } else if (lectura != e->estable &&
               (uint32_t)(ahora - e->t_cambio) >= ANTIRREBOTE_MS) {
        e->estable = lectura;                  /* nivel estable distinto: flanco válido */
        return e->estable ? +1 : -1;
    }
    return 0;
}

/* ISR de UART: solo registra el comando, NO entrega eventos al modelo */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart4) {
        rx_cmd = rx_byte;
        HAL_UART_Receive_IT(&huart4, &rx_byte, 1);
    }
}

/* Inicia la transmisión del bloque contiguo pendiente. Llamar con IRQ
   deshabilitadas o desde el callback de fin de transmisión. */
static void tx_iniciar(void)
{
    if (tx_ocupada || tx_head == tx_tail) return;
    uint16_t len = (tx_head > tx_tail) ? (uint16_t)(tx_head - tx_tail)
                                       : (uint16_t)(TX_BUF_SIZE - tx_tail);
    tx_len_en_curso = len;
    tx_ocupada = 1;
    HAL_UART_Transmit_IT(&huart4, &tx_buf[tx_tail], len);
}

/* Fin de transmisión: liberar lo enviado y continuar con lo pendiente */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart4) {
        tx_tail = (uint16_t)((tx_tail + tx_len_en_curso) % TX_BUF_SIZE);
        tx_ocupada = 0;
        tx_iniciar();
    }
}

/* No bloqueante: copia el texto al buffer y vuelve enseguida.
   La UART lo transmite en segundo plano por interrupción. */
static void uart_print(const char *s)
{
    __disable_irq();
    while (*s) {
        uint16_t siguiente = (uint16_t)((tx_head + 1u) % TX_BUF_SIZE);
        if (siguiente == tx_tail) {          /* buffer lleno: descartar el resto */
            tx_descartados += strlen(s);
            break;
        }
        tx_buf[tx_head] = (uint8_t)*s++;
        tx_head = siguiente;
    }
    tx_iniciar();
    __enable_irq();
}

/* Línea de diagnóstico: modo, puerta, operación y aviso (consulta al modelo) */
static void informar_estado(const char *prefijo)
{
    char buf[128];
    snprintf(buf, sizeof buf,
             "%s [%lu ms] modo=%s puerta=%s operacion=%s aviso=%s\r\n",
             prefijo, (unsigned long)HAL_GetTick(),
             statechartIface_get_indicador_grill(&horno) ? "GRILL" : "MICROONDAS",
             statechart_is_state_active(&horno, statechart_Operacion_PUERTA_ABIERTA) ? "ABIERTA" : "CERRADA",
             nombre_operacion(),
             statechartIface_get_aviso_activo(&horno) ? "ACTIVO" : "INACTIVO");
    uart_print(buf);
}

/* Desafío 3: diagnóstico periódico sin bloquear (misma técnica que el aviso) */
static void diagnostico_periodico(void)
{
    static uint32_t t_ultimo = 0;
    uint32_t ahora = HAL_GetTick();
    if ((uint32_t)(ahora - t_ultimo) >= periodo_diag_ms) {
        t_ultimo = ahora;
        diag_enviados++;
        informar_estado("DIAG");
    }
}

/* Entradas físicas y UART -> eventos del modelo.
   Se llama desde el Super Loop, nunca desde una ISR. */
static void procesar_entradas(void)
{
    /* --- Pulsadores de la ExpBoard (polling con antirrebote no bloqueante) --- */
    if (detectar_flanco(&sw_start) > 0) {            /* SW1: nueva pulsación */
        statechartIface_raise_startStop(&horno);
    }

    if (detectar_flanco(&sw_modo) > 0) {             /* SW2: nueva pulsación */
        statechartIface_raise_modo(&horno);
    }

#ifdef SW3_Pin
    int8_t f_puerta = detectar_flanco(&sw_puerta);   /* SW3: un pulsador, dos eventos */
    if (f_puerta > 0) {
        statechartIface_raise_abrir_puerta(&horno);  /* liberado -> presionado */
    } else if (f_puerta < 0) {
        statechartIface_raise_cerrar_puerta(&horno); /* presionado -> liberado */
    }
#endif

    /* --- Comandos UART (la ISR solo los registró en rx_cmd) --- */
    __disable_irq();                 /* leer y limpiar sin carrera con la ISR */
    uint8_t c = rx_cmd;
    rx_cmd = 0;
    __enable_irq();

    switch (c) {
        case 0:                      /* no hay comando pendiente */
        case '\r':
        case '\n':
            break;
        case 's': statechartIface_raise_startStop(&horno);     break;
        case 'm': statechartIface_raise_modo(&horno);          break;
        case 'a': statechartIface_raise_abrir_puerta(&horno);  break;
        case 'c': statechartIface_raise_cerrar_puerta(&horno); break;
        case '?': informar_estado("CONSULTA"); break;
        case 'r':                                   /* período rápido */
            periodo_diag_ms = PERIODO_DIAG_RAPIDO_MS;
            uart_print("Diagnostico cada 100 ms\r\n");
            break;
        case 'l':                                   /* período lento */
            periodo_diag_ms = PERIODO_DIAG_LENTO_MS;
            uart_print("Diagnostico cada 1000 ms\r\n");
            break;
        default:
            uart_print("Comando no reconocido (s/m/a/c ? r/l)\r\n");
            break;
    }
}

static const char *nombre_operacion(void)
{
    if (statechart_is_state_active(&horno, statechart_Operacion_FUNCIONANDO))    return "FUNCIONANDO";
    if (statechart_is_state_active(&horno, statechart_Operacion_AVISO))          return "AVISO";
    if (statechart_is_state_active(&horno, statechart_Operacion_PUERTA_ABIERTA)) return "PUERTA_ABIERTA";
    return "DETENIDO";
}

/* Salidas del modelo -> periféricos. Se llama en cada vuelta, así refleja
   cualquier reacción sin importar si vino de un pulsador, la UART o el timer. */
static void actualizar_salidas(void)
{
    observar_salidas();

    HAL_GPIO_WritePin(REDA_GPIO_Port,   REDA_Pin,   obs.mw     ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(YELA_GPIO_Port,   YELA_Pin,   obs.gr     ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GREENB_GPIO_Port, GREENB_Pin, obs.ind_mw ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(YELB_GPIO_Port,   YELB_Pin,   obs.ind_gr ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(REDB_GPIO_Port,   REDB_Pin,   obs.aviso  ? GPIO_PIN_SET : GPIO_PIN_RESET);

    /* Informe por UART solo cuando algo cambia */
    static uint8_t anterior = 0xFF;
    uint8_t actual = (obs.mw) | (obs.gr << 1) | (obs.ind_mw << 2) |
                     (obs.ind_gr << 3) | (obs.aviso << 4) |
                     (statechart_is_state_active(&horno, statechart_Operacion_FUNCIONANDO)    << 5) |
                     (statechart_is_state_active(&horno, statechart_Operacion_PUERTA_ABIERTA) << 6) |
                     (statechart_is_state_active(&horno, statechart_Operacion_AVISO)          << 7);
    if (actual != anterior) {
        anterior = actual;
        uint8_t abierta = statechart_is_state_active(&horno, statechart_Operacion_PUERTA_ABIERTA);
        char buf[128];
        snprintf(buf, sizeof buf,
                 "CAMBIO [%lu ms] %s | puerta %s | %s | mw=%d gr=%d ind_mw=%d ind_gr=%d aviso=%d\r\n",
                 (unsigned long)HAL_GetTick(),
                 obs.ind_gr ? "GRILL" : "MICROONDAS",
                 abierta ? "ABIERTA" : "CERRADA",
                 nombre_operacion(),
                 obs.mw, obs.gr, obs.ind_mw, obs.ind_gr, obs.aviso);
        uart_print(buf);
    }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_UART4_Init();
  /* USER CODE BEGIN 2 */
    /* Inicializar y activar el Statechart una sola vez, con los periféricos listos */
    statechart_init(&horno);
    statechart_enter(&horno);

  #ifdef SW3_Pin
    /* El modelo arranca con la puerta cerrada: si SW3 ya está presionado,
       sincronizar el estado físico con el modelo */
    if (HAL_GPIO_ReadPin(SW3_GPIO_Port, SW3_Pin) == GPIO_PIN_RESET) {
        sw_puerta.estable = 1;
        sw_puerta.leido   = 1;
        statechartIface_raise_abrir_puerta(&horno);
    }
  #endif

    HAL_UART_Receive_IT(&huart4, &rx_byte, 1);
    uart_print("Horno listo. SW1=startStop SW2=modo SW3=puerta | UART: s/m/a/c\r\n");
    actualizar_salidas();
    /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
	  procesar_entradas();     /* entradas -> eventos del modelo        */
	      servicio_temporal();     /* vencimientos -> evento de tiempo      */
	      actualizar_salidas();
	      diagnostico_periodico();  /* Desafío 3: estado cada N ms        */
//	      /* Latido: GREENA parpadea si el Super Loop está corriendo */
//	          static uint32_t t_latido = 0;
//	          if ((uint32_t)(HAL_GetTick() - t_latido) >= 500u) {
//	              t_latido = HAL_GetTick();
//	              HAL_GPIO_TogglePin(GREENA_GPIO_Port, GREENA_Pin);
//	          }

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief UART4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_UART4_Init(void)
{

  /* USER CODE BEGIN UART4_Init 0 */

  /* USER CODE END UART4_Init 0 */

  /* USER CODE BEGIN UART4_Init 1 */

  /* USER CODE END UART4_Init 1 */
  huart4.Instance = UART4;
  huart4.Init.BaudRate = 115200;
  huart4.Init.WordLength = UART_WORDLENGTH_8B;
  huart4.Init.StopBits = UART_STOPBITS_1;
  huart4.Init.Parity = UART_PARITY_NONE;
  huart4.Init.Mode = UART_MODE_TX_RX;
  huart4.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart4.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart4) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN UART4_Init 2 */

  /* USER CODE END UART4_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, REDA_Pin|GREENA_Pin|YELA_Pin|GREENB_Pin
                          |REDB_Pin|YELB_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : SW1_Pin SW2_Pin */
  GPIO_InitStruct.Pin = SW1_Pin|SW2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : SW3_Pin */
  GPIO_InitStruct.Pin = SW3_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(SW3_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : REDA_Pin GREENA_Pin YELA_Pin GREENB_Pin
                           REDB_Pin YELB_Pin */
  GPIO_InitStruct.Pin = REDA_Pin|GREENA_Pin|YELA_Pin|GREENB_Pin
                          |REDB_Pin|YELB_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

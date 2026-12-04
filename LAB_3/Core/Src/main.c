/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Laboratorio 4 - Temporizador programable bajo FreeRTOS
 *                   (CMSIS-RTOS2). Hitos 4, 5 y 6.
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

/*==============================================================================
 * ARQUITECTURA BAJO RTOS
 *------------------------------------------------------------------------------
 *  Contexto              Prioridad      Activacion          Responsabilidades
 *  --------------------  -------------  ------------------  -------------------
 *  TareaDisplay          High           periodica 2 ms      multiplexado del
 *                                       (osDelayUntil)      display + onda del
 *                                                           buzzer (250 Hz)
 *  TareaControl          AboveNormal    periodica 10 ms     pulsadores (polling
 *                                       (osDelayUntil)      + antirrebote),
 *                                                           base de 1 s, maquina
 *                                                           de estados, buffer
 *                                                           del display
 *  TareaUART             Normal         por byte en cola    armar linea,
 *                                                           interpretar comando,
 *                                       (timeout 10 ms)     TODAS las
 *                                                           transmisiones
 *  TareaDiagnostico      BelowNormal    periodica 5 s       (Desafio 3) arma un
 *                                       (osDelayUntil)      resumen del sistema
 *                                                           para TareaUART
 *  ISR UART4 (callback)  -              por byte recibido   encolar el byte y
 *                                                           rearmar
 *  ISR TIM6 (generada)   -              1 ms                tick de la HAL
 *
 *  Comunicacion entre contextos:
 *    ISR UART  -> TareaUART    : cola del RTOS colaRxUart (bytes)
 *    TareaUART -> TareaControl : cola del RTOS colaEventos (Evento_t)
 *    TareaControl -> TareaUART : flag notificar_alarma
 *    TareaDiagnostico -> TareaUART : diag_msg[] + flag diag_pendiente
 *    TareaControl -> TareaDisplay : display_buffer[] y buzzer_activo
 *
 *  Regla clave: el estado del temporizador (estado_actual, tiempo_restante)
 *  SOLO lo escribe TareaControl. Los demas contextos solo lo leen.
 *============================================================================*/

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <string.h>    /* strlen()                         */
#include <strings.h>   /* strcasecmp(), strncasecmp()      */
#include <stdio.h>     /* sprintf(), sscanf()              */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct {
    GPIO_TypeDef   *puerto;
    uint16_t        pin;
    GPIO_PinState   estado_anterior;
    uint32_t        ultimo_cambio;      /* tick del kernel del ultimo cambio */
} Boton_t;

typedef enum {
    EVENTO_NINGUNO = 0,
    EVENTO_START_PAUSE,
    EVENTO_RESET,
    EVENTO_SET,
    EVENTO_STATUS,
    EVENTO_TICK_1S
} TipoEvento_t;

typedef struct {
    TipoEvento_t tipo;
    uint32_t     dato;                  /* segundos, solo para EVENTO_SET */
} Evento_t;

typedef enum {
    ESTADO_DETENIDO = 0,
    ESTADO_EJECUTANDO,
    ESTADO_PAUSADO,
    ESTADO_ALARMA
} EstadoTemporizador_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define SEG_A_BIT   (1 << 0)
#define SEG_B_BIT   (1 << 1)
#define SEG_C_BIT   (1 << 2)
#define SEG_D_BIT   (1 << 3)
#define SEG_E_BIT   (1 << 4)
#define SEG_F_BIT   (1 << 5)
#define SEG_G_BIT   (1 << 6)
#define SEG_DP_BIT  (1 << 7)

#define CANTIDAD_DIGITOS     4
#define DEBOUNCE_MS          30
#define TIEMPO_INICIAL_S     30          /* tiempo por defecto (Hito 4)        */

#define PERIODO_DISPLAY_MS   2           /* 4 digitos -> 125 Hz por digito     */
#define PERIODO_CONTROL_MS   10
#define PERIODO_UART_MS      10
#define PERIODO_DIAG_MS      60000        /* Desafio 3: diagnostico cada 5 s    */
#define DIAG_MSG_SIZE        96          /* largo maximo del mensaje de diag.  */

#define COLA_RX_LARGO        64          /* bytes recibidos aun no procesados  */
#define COLA_EVENTOS_LARGO   8           /* comandos en espera para Control    */
#define UART_LINEA_SIZE      32          /* largo maximo de un comando         */

/* Convierte milisegundos a ticks del kernel, sin asumir que el tick es 1 ms */
#define MS_A_TICKS(ms)       (((uint32_t)(ms) * osKernelGetTickFreq()) / 1000U)
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart4;

/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 128 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* USER CODE BEGIN PV */

/* ---------- Display ---------- */
static const uint8_t patrones[10] = {
    /* 0 */ SEG_A_BIT | SEG_B_BIT | SEG_C_BIT | SEG_D_BIT | SEG_E_BIT | SEG_F_BIT,
    /* 1 */ SEG_B_BIT | SEG_C_BIT,
    /* 2 */ SEG_A_BIT | SEG_B_BIT | SEG_D_BIT | SEG_E_BIT | SEG_G_BIT,
    /* 3 */ SEG_A_BIT | SEG_B_BIT | SEG_C_BIT | SEG_D_BIT | SEG_G_BIT,
    /* 4 */ SEG_B_BIT | SEG_C_BIT | SEG_F_BIT | SEG_G_BIT,
    /* 5 */ SEG_A_BIT | SEG_C_BIT | SEG_D_BIT | SEG_F_BIT | SEG_G_BIT,
    /* 6 */ SEG_A_BIT | SEG_C_BIT | SEG_D_BIT | SEG_E_BIT | SEG_F_BIT | SEG_G_BIT,
    /* 7 */ SEG_A_BIT | SEG_B_BIT | SEG_C_BIT,
    /* 8 */ SEG_A_BIT | SEG_B_BIT | SEG_C_BIT | SEG_D_BIT | SEG_E_BIT | SEG_F_BIT | SEG_G_BIT,
    /* 9 */ SEG_A_BIT | SEG_B_BIT | SEG_C_BIT | SEG_D_BIT | SEG_F_BIT | SEG_G_BIT,
};

/* Escrito por TareaControl, leido por TareaDisplay. Indice 0 = digito derecho */
static volatile uint8_t display_buffer[CANTIDAD_DIGITOS];

/* Escrito por TareaControl, leido por TareaDisplay (que genera la onda) */
static volatile uint8_t buzzer_activo = 0;

/* ---------- Pulsadores (solo los usa TareaControl) ---------- */
static Boton_t boton_sw1 = {SW1_GPIO_Port, SW1_Pin, GPIO_PIN_RESET, 0};
static Boton_t boton_sw2 = {SW2_GPIO_Port, SW2_Pin, GPIO_PIN_RESET, 0};

/* ---------- Estado del temporizador (unico escritor: TareaControl) ---------- */
static volatile EstadoTemporizador_t estado_actual = ESTADO_DETENIDO;
static volatile uint32_t tiempo_restante    = TIEMPO_INICIAL_S;
static uint32_t          tiempo_configurado = TIEMPO_INICIAL_S;
static uint32_t          proximo_segundo    = 0;  /* tick absoluto del proximo TICK_1S */

/* ---------- UART: ISR -> TareaUART (cola del RTOS) ---------- */
static volatile uint8_t uart_byte_rx;      /* donde la HAL deja cada byte    */
osMessageQueueId_t colaRxUart;             /* bytes recibidos (uint8_t)      */

/* ---------- TareaUART -> TareaControl (cola del RTOS) ---------- */
osMessageQueueId_t colaEventos;            /* eventos ya interpretados       */

/* ---------- TareaControl -> TareaUART ---------- */
static volatile uint8_t notificar_alarma = 0;

/* ---------- Desafio 3: TareaDiagnostico -> TareaUART ----------
 * Handoff de un mensaje: el diagnostico solo escribe diag_msg[] cuando
 * diag_pendiente == 0 y despues lo pone en 1; TareaUART lo transmite y lo
 * vuelve a 0. Un escritor por paso -> no hace falta mutex ni semaforo. */
static char             diag_msg[DIAG_MSG_SIZE];
static volatile uint8_t diag_pendiente  = 0;
static volatile uint8_t diag_habilitado = 1;     /* comandos DIAG ON / DIAG OFF */

/* ---------- Tareas ---------- */
osThreadId_t displayTaskHandle;
const osThreadAttr_t displayTask_attributes = {
    .name = "TareaDisplay",
    .stack_size = 256 * 4,
    .priority = (osPriority_t) osPriorityHigh,
};

osThreadId_t controlTaskHandle;
const osThreadAttr_t controlTask_attributes = {
    .name = "TareaControl",
    .stack_size = 384 * 4,
    .priority = (osPriority_t) osPriorityAboveNormal,
};

osThreadId_t uartTaskHandle;
const osThreadAttr_t uartTask_attributes = {
    .name = "TareaUART",
    .stack_size = 512 * 4,          /* sprintf/sscanf usan bastante stack */
    .priority = (osPriority_t) osPriorityNormal,
};

/* Desafio 3: la de menor prioridad de la aplicacion (funcion no esencial) */
osThreadId_t diagTaskHandle;
const osThreadAttr_t diagTask_attributes = {
    .name = "TareaDiagnostico",
    .stack_size = 384 * 4,          /* usa sprintf */
    .priority = (osPriority_t) osPriorityBelowNormal,
};
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_UART4_Init(void);
void StartDefaultTask(void *argument);

/* USER CODE BEGIN PFP */
/* Tareas */
void TareaDisplay(void *argument);
void TareaControl(void *argument);
void TareaUART(void *argument);
void TareaDiagnostico(void *argument);

/* Display (auxiliares) */
static void Display_SeleccionarDigito(uint8_t digito);
static void Display_EscribirPatron(uint8_t patron);
static void Display_Refrescar(void);
static void Display_ActualizarBuffer(uint32_t tiempo_seg);

/* Pulsadores (auxiliares) */
static uint8_t  Boton_NuevaPulsacion(Boton_t *boton);
static Evento_t LeerPulsadores(void);

/* Control */
static void ProcesarEvento(Evento_t evento);
static void Buzzer_Encender(void);
static void Buzzer_Apagar(void);

/* UART (auxiliares de TareaUART) */
static Evento_t Interpreter(const char *comando_str);
static void ProcesarComando(const char *linea);
static void ResponderStatus(void);
static void Tiempo_FormatoMMSS(uint32_t tiempo_seg, char *buffer_salida);
static void UART_Enviar(const char *texto);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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
  /* Cargar el valor inicial en el display antes de que arranque el refresco */
  Display_ActualizarBuffer(tiempo_restante);
  /* La recepcion UART se arma despues de crear las colas (RTOS_QUEUES),
   * porque el callback encola en colaRxUart. */
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* ISR -> TareaUART: un byte por mensaje */
  colaRxUart  = osMessageQueueNew(COLA_RX_LARGO, sizeof(uint8_t), NULL);
  /* TareaUART -> TareaControl: un Evento_t por mensaje */
  colaEventos = osMessageQueueNew(COLA_EVENTOS_LARGO, sizeof(Evento_t), NULL);

  /* Recien ahora, con la cola creada, se arma la recepcion de a 1 byte */
  HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  displayTaskHandle = osThreadNew(TareaDisplay, NULL, &displayTask_attributes);
  controlTaskHandle = osThreadNew(TareaControl, NULL, &controlTask_attributes);
  uartTaskHandle    = osThreadNew(TareaUART,    NULL, &uartTask_attributes);
  diagTaskHandle    = osThreadNew(TareaDiagnostico, NULL, &diagTask_attributes);
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  *        HSI 16 MHz -> PLL -> 84 MHz (igual que el Laboratorio 3)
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
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 84;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief UART4 Initialization Function (115200 8N1)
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
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, PC0_Pin|PC2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(BUZZ_GPIO_Port, BUZZ_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, B_Pin|D_Pin|Punto_Pin|C_Pin
                          |G_Pin|E_Pin|A_Pin|F_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : PC0_Pin PC2_Pin */
  GPIO_InitStruct.Pin = PC0_Pin|PC2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : SW2_Pin SW1_Pin */
  GPIO_InitStruct.Pin = SW2_Pin|SW1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;      /* pull-down externo en la placa */
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : BUZZ_Pin */
  GPIO_InitStruct.Pin = BUZZ_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(BUZZ_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : B_Pin D_Pin Punto_Pin C_Pin
                           G_Pin E_Pin A_Pin F_Pin */
  GPIO_InitStruct.Pin = B_Pin|D_Pin|Punto_Pin|C_Pin
                          |G_Pin|E_Pin|A_Pin|F_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/*==============================================================================
 *                                 TAREAS
 *============================================================================*/

/**
 * @brief TareaDisplay - prioridad alta, periodica cada 2 ms.
 *
 * Reemplaza lo que en el Lab 3 hacia la ISR de TIM6 (TIM6 ahora es la base
 * de tiempo de la HAL). Es la tarea de mayor prioridad porque un retraso se
 * ve como parpadeo; su tiempo de ejecucion es de pocos microsegundos, asi
 * que no perjudica a las demas. Usa osDelayUntil() para que el periodo no
 * acumule deriva.
 */
void TareaDisplay(void *argument)
{
    (void)argument;
    const uint32_t periodo = MS_A_TICKS(PERIODO_DISPLAY_MS);
    uint32_t proxima_activacion = osKernelGetTickCount();

    for (;;)
    {
        Display_Refrescar();

        /* Onda cuadrada para el buzzer: toggle cada 2 ms -> 250 Hz */
        if (buzzer_activo)
        {
            HAL_GPIO_TogglePin(BUZZ_GPIO_Port, BUZZ_Pin);
        }

        proxima_activacion += periodo;
        osDelayUntil(proxima_activacion);   /* Blocked hasta el proximo instante */
    }
}

/**
 * @brief TareaControl - prioridad sobre normal, periodica cada 10 ms.
 *
 * Reune las tres fuentes de eventos (pulsadores, UART y base de 1 s) y es el
 * UNICO lugar donde cambia el estado del temporizador.
 *
 * TICK_1S: ya no se deriva contando interrupciones de 2 ms. Se guarda el
 * instante absoluto (en ticks del kernel) del proximo segundo y se avanza de
 * a 1000 ms: no hay deriva acumulada y el error de cada tick es menor que el
 * periodo de la tarea (10 ms). Al dar START se re-referencia, asi el primer
 * segundo dura un segundo completo.
 */
void TareaControl(void *argument)
{
    (void)argument;
    const uint32_t periodo = MS_A_TICKS(PERIODO_CONTROL_MS);
    uint32_t proxima_activacion = osKernelGetTickCount();

    for (;;)
    {
        /* --- Fuente 1: pulsadores (polling + antirrebote) --- */
        Evento_t evento_boton = LeerPulsadores();
        if (evento_boton.tipo != EVENTO_NINGUNO)
        {
            ProcesarEvento(evento_boton);
        }

        /* --- Fuente 2: comando ya interpretado por TareaUART --- */
        /* Timeout 0: si la cola esta vacia vuelve enseguida. Control NO se
         * bloquea aca porque tambien debe atender pulsadores y el segundo;
         * su bloqueo es el osDelayUntil del final. */
        Evento_t evento_cmd;
        while (osMessageQueueGet(colaEventos, &evento_cmd, NULL, 0) == osOK)
        {
            ProcesarEvento(evento_cmd);
        }

        /* --- Fuente 3: base de tiempo de 1 s --- */
        if ((estado_actual == ESTADO_EJECUTANDO) &&
            ((int32_t)(osKernelGetTickCount() - proximo_segundo) >= 0))
        {
            proximo_segundo += MS_A_TICKS(1000);
            Evento_t evento_tick = { EVENTO_TICK_1S, 0 };
            ProcesarEvento(evento_tick);
        }

        proxima_activacion += periodo;
        osDelayUntil(proxima_activacion);
    }
}

/**
 * @brief TareaUART - prioridad normal (la mas baja de la aplicacion).
 *
 * Se BLOQUEA en la cola de recepcion (osMessageQueueGet): el RTOS la
 * despierta apenas la ISR encola un byte. Con los bytes arma la linea, la
 * interpreta y envia el evento a TareaControl por colaEventos.
 *
 * La espera tiene un timeout de 10 ms (y no osWaitForever) porque la tarea
 * tambien debe enviar los avisos de ALARM y de diagnostico, que llegan por
 * flags y no por la cola. Si no llega ningun byte en 10 ms, se despierta,
 * revisa esos flags y vuelve a esperar.
 *
 * Es la unica tarea que transmite por UART, por eso no hace falta mutex.
 * HAL_UART_Transmit() es por polling, pero como Display y Control tienen
 * mayor prioridad, la expropian cuando les toca y no se ven afectadas.
 */
void TareaUART(void *argument)
{
    (void)argument;
    char    linea[UART_LINEA_SIZE];
    uint8_t largo = 0;
    uint8_t desborde = 0;

    for (;;)
    {
        /* Notificacion de alarma pedida por TareaControl */
        if (notificar_alarma)
        {
            notificar_alarma = 0;
            UART_Enviar("ALARM\r\n");
        }

        /* Desafio 3: mensaje de diagnostico preparado por TareaDiagnostico */
        if (diag_pendiente)
        {
            UART_Enviar(diag_msg);
            diag_pendiente = 0;           /* libera el buffer para el proximo */
        }

        /* Red de seguridad: si la recepcion quedo desarmada (por ejemplo, el
         * rearme dentro del callback devolvio HAL_BUSY mientras se
         * transmitia, o hubo un error), se vuelve a armar desde aca. */
        if (huart4.RxState == HAL_UART_STATE_READY)
        {
            HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
        }

        /* Esperar un byte: Blocked hasta que la ISR encole uno o pasen 10 ms */
        uint8_t byte;
        if (osMessageQueueGet(colaRxUart, &byte, NULL,
                              MS_A_TICKS(PERIODO_UART_MS)) == osOK)
        {
            char c = (char)byte;

            if (c == '\r' || c == '\n')
            {
                if (desborde)
                {
                    UART_Enviar("ERROR\r\n");   /* comando demasiado largo */
                }
                else if (largo > 0)
                {
                    linea[largo] = '\0';
                    ProcesarComando(linea);
                }
                largo = 0;
                desborde = 0;
            }
            else if (largo < (UART_LINEA_SIZE - 1))
            {
                linea[largo++] = c;
            }
            else
            {
                desborde = 1;
            }
        }
        /* Si fue timeout, simplemente vuelve a revisar flags y a esperar */
    }
}

/**
 * @brief TareaDiagnostico (Desafio 3) - prioridad BelowNormal, cada 5 s.
 *
 * Arma un resumen del sistema (uptime, estado, tiempo restante, tiempo
 * configurado y alarma) y se lo entrega a TareaUART para que lo transmita.
 *
 * Periodo (5 s): suficiente para supervisar el sistema sin saturar la
 * terminal ni mezclarse con las respuestas a comandos. Se usa osDelayUntil()
 * para que el reporte sea estrictamente periodico.
 *
 * Prioridad (la mas baja de la aplicacion): es una funcion no esencial, asi
 * que nunca debe retrasar al display, al control ni a la atencion de
 * comandos. Si alguna vez no llega a ejecutarse a tiempo, solo se atrasa un
 * reporte. Ademas no transmite por si misma: si TareaUART todavia no envio
 * el reporte anterior, el actual se descarta en lugar de bloquear.
 */
void TareaDiagnostico(void *argument)
{
    (void)argument;
    const uint32_t periodo = MS_A_TICKS(PERIODO_DIAG_MS);
    uint32_t proxima_activacion = osKernelGetTickCount() + periodo;

    for (;;)
    {
        osDelayUntil(proxima_activacion);
        proxima_activacion += periodo;

        if (!diag_habilitado || diag_pendiente)
        {
            continue;   /* deshabilitado, o el anterior aun no se envio */
        }

        /* Copia local del estado (lo escribe TareaControl) */
        EstadoTemporizador_t estado = estado_actual;
        uint32_t restante   = tiempo_restante;
        uint32_t config     = tiempo_configurado;
        uint32_t uptime_s   = osKernelGetTickCount() / osKernelGetTickFreq();

        static const char *nombres[] = { "STOPPED", "RUNNING", "PAUSED", "ALARM" };
        char t_rest[8], t_conf[8];
        Tiempo_FormatoMMSS(restante, t_rest);
        Tiempo_FormatoMMSS(config,   t_conf);

        snprintf(diag_msg, sizeof(diag_msg),
                 "[DIAG] up=%lus estado=%s restante=%s config=%s alarma=%s\r\n",
                 (unsigned long)uptime_s,
                 (estado <= ESTADO_ALARMA) ? nombres[estado] : "UNKNOWN",
                 t_rest, t_conf,
                 (estado == ESTADO_ALARMA) ? "SI" : "NO");

        diag_pendiente = 1;     /* publicar al final, con el mensaje completo */
    }
}

/*==============================================================================
 *                           INTERRUPCIONES / CALLBACKS
 *============================================================================*/

/**
 * @brief Callback de recepcion UART: SOLO encola el byte y rearma.
 *
 * IMPORTANTE: como llama a una funcion del RTOS, la interrupcion UART4 debe
 * tener prioridad NVIC numerica >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY
 * (5 por defecto en CubeMX). Con prioridad 0..4 el sistema puede colgarse.
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == UART4)
    {
        uint8_t byte = uart_byte_rx;

        /* Timeout OBLIGATORIAMENTE 0: una ISR nunca puede bloquearse.
         * Si la cola esta llena, el byte se descarta. Ademas despierta a
         * TareaUART si estaba bloqueada esperando en la cola. */
        osMessageQueuePut(colaRxUart, &byte, 0, 0);

        HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
    }
}

/**
 * @brief Ante un error (overrun, ruido, framing) la HAL corta la recepcion.
 *        Se rearma para que el UART no quede "sordo".
 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == UART4)
    {
        HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
    }
}

/*==============================================================================
 *                         LOGICA DE CONTROL (TareaControl)
 *============================================================================*/

/**
 * @brief Maquina de estados. Se ejecuta SIEMPRE en el contexto de TareaControl.
 */
static void ProcesarEvento(Evento_t evento)
{
    switch (evento.tipo)
    {
        case EVENTO_START_PAUSE:
            if (estado_actual == ESTADO_DETENIDO || estado_actual == ESTADO_PAUSADO)
            {
                /* El primer segundo despues de arrancar es completo */
                proximo_segundo = osKernelGetTickCount() + MS_A_TICKS(1000);
                estado_actual = ESTADO_EJECUTANDO;
            }
            else if (estado_actual == ESTADO_EJECUTANDO)
            {
                estado_actual = ESTADO_PAUSADO;
            }
            /* En ALARMA no tiene efecto */
            break;

        case EVENTO_RESET:
            /* Comportamiento en dos pasos:
             *   1ra pulsacion con la cuenta corriendo -> frena (PAUSADO)
             *   2da pulsacion (PAUSADO o ALARMA)      -> reinicia (DETENIDO)
             * En DETENIDO no hace nada. */
            if (estado_actual == ESTADO_EJECUTANDO)
            {
                estado_actual = ESTADO_PAUSADO;
            }
            else if (estado_actual == ESTADO_PAUSADO || estado_actual == ESTADO_ALARMA)
            {
                estado_actual = ESTADO_DETENIDO;
                tiempo_restante = tiempo_configurado;
                Buzzer_Apagar();
                Display_ActualizarBuffer(tiempo_restante);
            }
            break;

        case EVENTO_SET:
            /* Se acepta en DETENIDO, PAUSADO o ALARMA (no mientras corre).
             * Carga el tiempo nuevo y deja el temporizador listo para START. */
            if (estado_actual != ESTADO_EJECUTANDO)
            {
                Buzzer_Apagar();                   /* por si estaba en ALARMA */
                estado_actual      = ESTADO_DETENIDO;
                tiempo_configurado = evento.dato;
                tiempo_restante    = evento.dato;
                Display_ActualizarBuffer(tiempo_restante);
            }
            break;

        case EVENTO_TICK_1S:
            if (estado_actual == ESTADO_EJECUTANDO)
            {
                if (tiempo_restante > 0)
                {
                    tiempo_restante--;
                    Display_ActualizarBuffer(tiempo_restante);
                }
                if (tiempo_restante == 0)
                {
                    estado_actual = ESTADO_ALARMA;
                    Buzzer_Encender();
                    notificar_alarma = 1;     /* lo transmite TareaUART */
                }
            }
            break;

        case EVENTO_STATUS:   /* consulta: la responde TareaUART, no cambia estado */
        case EVENTO_NINGUNO:
        default:
            break;
    }
}

static void Buzzer_Encender(void)
{
    buzzer_activo = 1;
}

static void Buzzer_Apagar(void)
{
    /* Primero bajar la bandera (TareaDisplay deja de conmutar) y despues
     * forzar el pin a bajo, para que no quede energizado. */
    buzzer_activo = 0;
    HAL_GPIO_WritePin(BUZZ_GPIO_Port, BUZZ_Pin, GPIO_PIN_RESET);
}

/*==============================================================================
 *                         PULSADORES (aux. de TareaControl)
 *============================================================================*/

static uint8_t Boton_NuevaPulsacion(Boton_t *boton)
{
    GPIO_PinState nivel = HAL_GPIO_ReadPin(boton->puerto, boton->pin);
    uint32_t ahora = osKernelGetTickCount();
    uint8_t pulsado = 0;

    if ((nivel != boton->estado_anterior) &&
        ((ahora - boton->ultimo_cambio) > MS_A_TICKS(DEBOUNCE_MS)))
    {
        boton->ultimo_cambio   = ahora;
        boton->estado_anterior = nivel;

        if (nivel == GPIO_PIN_SET)    /* solo flanco de subida */
        {
            pulsado = 1;
        }
    }
    return pulsado;
}

static Evento_t LeerPulsadores(void)
{
    Evento_t evento = { EVENTO_NINGUNO, 0 };

    if (Boton_NuevaPulsacion(&boton_sw1))
    {
        evento.tipo = EVENTO_START_PAUSE;
    }
    else if (Boton_NuevaPulsacion(&boton_sw2))
    {
        evento.tipo = EVENTO_RESET;
    }
    return evento;
}

/*==============================================================================
 *                                DISPLAY (auxiliares)
 *============================================================================*/

static void Display_SeleccionarDigito(uint8_t digito)
{
    HAL_GPIO_WritePin(PC0_GPIO_Port, PC0_Pin, (digito & 0x01) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(PC2_GPIO_Port, PC2_Pin, (digito & 0x02) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void Display_EscribirPatron(uint8_t patron)
{
    HAL_GPIO_WritePin(A_GPIO_Port,     A_Pin,     (patron & SEG_A_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(B_GPIO_Port,     B_Pin,     (patron & SEG_B_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(C_GPIO_Port,     C_Pin,     (patron & SEG_C_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(D_GPIO_Port,     D_Pin,     (patron & SEG_D_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(E_GPIO_Port,     E_Pin,     (patron & SEG_E_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(F_GPIO_Port,     F_Pin,     (patron & SEG_F_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(G_GPIO_Port,     G_Pin,     (patron & SEG_G_BIT)  ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(Punto_GPIO_Port, Punto_Pin, (patron & SEG_DP_BIT) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/**
 * @brief Un paso del multiplexado (llamado por TareaDisplay cada 2 ms).
 */
static void Display_Refrescar(void)
{
    static uint8_t digito_actual = 0;

    Display_EscribirPatron(0x00);                         /* evita ghosting */
    digito_actual = (uint8_t)((digito_actual + 1U) % CANTIDAD_DIGITOS);
    Display_SeleccionarDigito(digito_actual);
    Display_EscribirPatron(display_buffer[digito_actual]);
}

/**
 * @brief Convierte segundos a patrones MM.SS. Se llama desde TareaControl
 *        (contexto de tarea, puede hacer divisiones sin problema).
 */
static void Display_ActualizarBuffer(uint32_t tiempo_seg)
{
    uint32_t minutos = tiempo_seg / 60;
    uint32_t segs    = tiempo_seg % 60;

    display_buffer[3] = patrones[(minutos / 10) % 10];
    display_buffer[2] = patrones[minutos % 10] | SEG_DP_BIT;
    display_buffer[1] = patrones[segs / 10];
    display_buffer[0] = patrones[segs % 10];
}

/*==============================================================================
 *                              UART (aux. de TareaUART)
 *============================================================================*/

static void UART_Enviar(const char *texto)
{
    HAL_UART_Transmit(&huart4, (uint8_t *)texto, (uint16_t)strlen(texto), 100);
}

/**
 * @brief Ejecuta un comando completo y responde.
 *
 * Los comandos que modifican el estado se envian a TareaControl por la
 * cola colaEventos. STATUS es solo una consulta: se responde aca, despues
 * de esperar a que Control haya aplicado los comandos anteriores.
 */
static void ProcesarComando(const char *linea)
{
    /* Desafio 3: configuracion del diagnostico. No es un evento del
     * temporizador, asi que se resuelve aca sin pasar por TareaControl. */
    if (strcasecmp(linea, "DIAG ON") == 0)
    {
        diag_habilitado = 1;
        UART_Enviar("OK\r\n");
        return;
    }
    if (strcasecmp(linea, "DIAG OFF") == 0)
    {
        diag_habilitado = 0;
        UART_Enviar("OK\r\n");
        return;
    }

    Evento_t evento = Interpreter(linea);

    if (evento.tipo == EVENTO_NINGUNO)
    {
        UART_Enviar("ERROR\r\n");
        return;
    }

    if (evento.tipo == EVENTO_STATUS)
    {
        /* Que STATUS refleje los comandos anteriores: esperar (Blocked) a
         * que TareaControl vacie la cola de eventos. Como Control tiene mas
         * prioridad, cuando saca un evento lo procesa enseguida. */
        while (osMessageQueueGetCount(colaEventos) > 0)
        {
            osDelay(1);
        }
        ResponderStatus();
    }
    else
    {
        /* Enviar el evento a TareaControl. Si la cola estuviera llena
         * (8 comandos sin procesar), se responde ERROR. */
        if (osMessageQueuePut(colaEventos, &evento, 0,
                              MS_A_TICKS(PERIODO_CONTROL_MS)) != osOK)
        {
            UART_Enviar("ERROR\r\n");
            return;
        }
    }

    UART_Enviar("OK\r\n");
}

static Evento_t Interpreter(const char *comando_str)
{
    Evento_t evento = { EVENTO_NINGUNO, 0 };

    /* START y PAUSE generan el mismo evento (toggle), como en el Lab 3 */
    if (strcasecmp(comando_str, "START") == 0 ||
        strcasecmp(comando_str, "PAUSE") == 0)
    {
        evento.tipo = EVENTO_START_PAUSE;
    }
    else if (strcasecmp(comando_str, "RESET") == 0)
    {
        evento.tipo = EVENTO_RESET;
    }
    else if (strcasecmp(comando_str, "STATUS") == 0)
    {
        evento.tipo = EVENTO_STATUS;
    }
    else if (strncasecmp(comando_str, "SET", 3) == 0)
    {
        int minutos, segs;

        /* Formato MM.SS (ej: SET 01.30) */
        if (sscanf(comando_str, "%*s %d.%d", &minutos, &segs) == 2 &&
            minutos >= 0 && minutos <= 99 && segs >= 0 && segs <= 59)
        {
            evento.tipo = EVENTO_SET;
            evento.dato = (uint32_t)(minutos * 60 + segs);
        }
    }
    return evento;
}

static void Tiempo_FormatoMMSS(uint32_t tiempo_seg, char *buffer_salida)
{
    sprintf(buffer_salida, "%02lu.%02lu",
            (unsigned long)(tiempo_seg / 60), (unsigned long)(tiempo_seg % 60));
}

static void ResponderStatus(void)
{
    char tiempo_str[8];
    char respuesta[24];

    /* Copia local: TareaControl puede modificarlos en cualquier momento */
    EstadoTemporizador_t estado = estado_actual;
    uint32_t tiempo = tiempo_restante;

    Tiempo_FormatoMMSS(tiempo, tiempo_str);

    switch (estado)
    {
        case ESTADO_DETENIDO:   sprintf(respuesta, "STOPPED %s\r\n", tiempo_str); break;
        case ESTADO_EJECUTANDO: sprintf(respuesta, "RUNNING %s\r\n", tiempo_str); break;
        case ESTADO_PAUSADO:    sprintf(respuesta, "PAUSED %s\r\n",  tiempo_str); break;
        case ESTADO_ALARMA:     sprintf(respuesta, "ALARM %s\r\n",   tiempo_str); break;
        default:                sprintf(respuesta, "UNKNOWN\r\n");                break;
    }
    UART_Enviar(respuesta);
}

/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartDefaultTask */
/**
 * @brief  Function implementing the defaultTask thread.
 *         No se usa: termina para no consumir CPU (en el Lab original hacia
 *         osDelay(1) en loop, despertandose 1000 veces por segundo).
 *         Alternativa: eliminarla desde CubeMX.
 * @param  argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN 5 */
  (void)argument;
  osThreadExit();
  /* USER CODE END 5 */
}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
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
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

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

/*==============================================================================
 * DESCRIPCION GENERAL DEL PROGRAMA
 *------------------------------------------------------------------------------
 * Temporizador de cuenta regresiva (countdown) sobre STM32F4 @ 84 MHz.
 *
 * HARDWARE:
 *   - Display de 4 digitos 7 segmentos multiplexado.
 *       * Segmentos A..G + punto -> puerto GPIOD
 *       * Seleccion de digito (0..3) -> PC0 y PC2 (2 bits -> decodificador 2 a 4)
 *   - 2 pulsadores: SW1 (start/pause) y SW2 (reset), en GPIOA.
 *   - 1 buzzer en el pin BUZZ.
 *   - UART4 a 115200 8N1 para control remoto por comandos de texto.
 *
 * ARQUITECTURA:
 *   Esta armado como "generador de eventos + maquina de estados".
 *   Las interrupciones NO hacen logica: solo levantan banderas (flags).
 *   El while(1) del main lee esas banderas, arma un Evento_t y se lo pasa
 *   a ProcesarEvento(), que es el unico lugar donde cambia el estado.
 *
 *   Fuentes de eventos:
 *     1) Pulsadores  -> se leen por polling con antirrebote por software.
 *     2) Tick de 1 s -> derivado de la interrupcion de TIM6 (cada 2 ms).
 *     3) UART        -> comandos de texto: START, PAUSE, RESET, STATUS, SET n
 *
 * TIM6 (cada 2 ms) hace tres cosas:
 *     a) refrescar un digito del display (multiplexado)
 *     b) conmutar el pin del buzzer si esta sonando (onda cuadrada de ~250 Hz)
 *     c) contar 500 interrupciones para generar el tick de 1 segundo
 *============================================================================*/

/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "string.h"    /* strlen()                                            */
#include "strings.h"   /* strcasecmp() y strncasecmp(): comparar sin distinguir
                        * mayusculas/minusculas (asi "start" y "START" valen)  */
#include "stdio.h"     /* sprintf() y sscanf(): formatear y parsear texto      */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* Descriptor de un pulsador. Guarda el hardware (puerto+pin) junto con el
 * estado necesario para el antirrebote, de modo que una misma funcion sirva
 * para cualquier boton pasandole un puntero a su estructura. */
typedef struct {
    GPIO_TypeDef *puerto;            /* Puerto GPIO donde esta el boton       */
    uint16_t pin;                    /* Numero de pin dentro de ese puerto    */
    GPIO_PinState estado_anterior;   /* Ultimo nivel leido (para detectar flanco) */
    uint32_t ultimo_cambio;          /* Marca de tiempo (ms) del ultimo cambio
                                      * valido: sirve para el antirrebote     */
} Boton_t;

/* Todas las cosas que le pueden "pasar" al sistema. Da igual si vienen de un
 * boton, del timer o del UART: una vez convertidas en evento, se procesan
 * todas por el mismo camino. */
typedef enum {
    EVENTO_NINGUNO = 0,   /* No paso nada / comando invalido                  */
    EVENTO_START_PAUSE,   /* Alternar entre correr y pausar                   */
    EVENTO_RESET,         /* Volver al tiempo configurado y detener           */
    EVENTO_SET,           /* Cargar un tiempo nuevo (usa el campo 'dato')     */
    EVENTO_STATUS,        /* Pedir por UART el estado actual                  */
    EVENTO_TICK_1S        /* Paso 1 segundo                                   */
} TipoEvento_t;

/* Estados posibles del temporizador. La transicion entre ellos esta toda
 * concentrada en ProcesarEvento(). */
typedef enum {
    ESTADO_DETENIDO = 0,  /* En reposo, se puede cargar un tiempo con SET     */
    ESTADO_EJECUTANDO,    /* Descontando 1 seg por segundo                    */
    ESTADO_PAUSADO,       /* Congelado, conserva el tiempo restante           */
    ESTADO_ALARMA         /* Llego a cero: el buzzer esta sonando             */
} EstadoTemporizador_t;

/* Un evento = que paso + (opcionalmente) un dato asociado.
 * Se pasa por valor (es chico) para no tener problemas de punteros colgados. */
typedef struct {
    TipoEvento_t tipo;
    uint32_t dato;   /* usado solo por EVENTO_SET (segundos) */
} Evento_t;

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

#define CANTIDAD_DIGITOS  4
#define DEBOUNCE_MS  30       //Tiempo espera antirebote

#define UART_BUFFER_SIZE  32   /* Tamaño maximo de un comando recibido       */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim6;    /* Handle del timer TIM6 (base de tiempo de 2 ms) */

UART_HandleTypeDef huart4;  /* Handle del puerto serie UART4                  */

/* USER CODE BEGIN PV */

const uint8_t patrones[10] = {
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


/* Todas las variables que se modifican dentro de una
 * interrupcion y se leen en el main (o viceversa) llevan volatile. Sin eso,
 * el compilador podria cachear el valor en un registro y no enterarse nunca
 * de que cambio. */

/* Lo que se muestra en pantalla, ya convertido a patrones de segmentos.
 * El indice 0 es el digito de la derecha. La ISR solo lee de aca: el main
 * solo escribe aca. */
volatile uint8_t display_buffer[CANTIDAD_DIGITOS] = {0, 0, 0, 0};

volatile uint8_t digito_actual = 0;   /* Digito que se esta iluminando ahora  */

volatile uint32_t contador_2ms = 0;
volatile uint32_t centesimas = 0;
volatile uint32_t segundos = 0;
volatile uint8_t  cronometro_activo = 0;

/* flag: pide al main que vuelva a calcular display_buffer[].
 * Se usa para NO hacer divisiones ni conversiones dentro de una interrupcion. */
volatile uint8_t  flag_actualizar_buffer = 0;

/* Los dos pulsadores, inicializados con su puerto/pin y el estado de
 * antirrebote en cero. */
Boton_t boton_sw1 = {SW1_GPIO_Port, SW1_Pin, GPIO_PIN_RESET, 0};
Boton_t boton_sw2 = {SW2_GPIO_Port, SW2_Pin, GPIO_PIN_RESET, 0};

/* Byte que HAL_UART_Receive_IT escribe en cada interrupción */
volatile uint8_t uart_byte_rx;

/* Buffer donde se va armando el mensaje recibido */
volatile uint8_t uart_buffer[UART_BUFFER_SIZE];
volatile uint8_t uart_indice = 0;

volatile uint8_t uart_mensaje_listo = 0;

/* Estado de la maquina de estados. Arranca detenida. */
volatile EstadoTemporizador_t estado_actual = ESTADO_DETENIDO;

volatile uint32_t tiempo_restante = 0;     /* segundos que quedan, cuenta regresiva */
uint32_t tiempo_configurado = 0;           /* último valor cargado con SET, para RESET */

volatile uint32_t contador_2ms_seg = 0;    /* sub-contador para derivar 1s a partir de 2ms */

/* flag: la ISR del timer avisa que paso 1 segundo y el main lo convierte
 * en EVENTO_TICK_1S. */
volatile uint8_t evento_tick_pendiente = 0;

volatile uint8_t buzzer_activo = 0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM6_Init(void);
static void MX_UART4_Init(void);
/* USER CODE BEGIN PFP */
void Display_SeleccionarDigito(uint8_t digito);
void Display_EscribirPatron(uint8_t patron);
void Display_Refrescar(void);
void Display_ActualizarBuffer(uint32_t tiempo_seg);
uint8_t Boton_NuevaPulsacion(Boton_t *boton);
Evento_t Cronometro_ManejarPulsadores(void);
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart);
void ProcesarEvento(Evento_t evento);
Evento_t Interpreter(char *comando_str);
void Tiempo_FormatoMMSS(uint32_t tiempo_seg, char *buffer_salida);
void ResponderStatus(void);
void Buzzer_Encender(void);
void Buzzer_Apagar(void);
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
  MX_GPIO_Init();    /* Pines: segmentos, seleccion de digito, botones, buzzer */
  MX_TIM6_Init();    /* Timer de 2 ms (aun sin arrancar)                       */
  MX_UART4_Init();   /* Puerto serie a 115200                                  */
  /* USER CODE BEGIN 2 */

  /* Cargar el display con el valor inicial (00.00) antes de encender nada,
   * para que no se vea basura en el primer refresco. */
  Display_ActualizarBuffer(tiempo_restante);

  /* Arrancar TIM6 CON interrupcion habilitada (_IT). A partir de aca se
   * empieza a llamar HAL_TIM_PeriodElapsedCallback() cada 2 ms. */
  HAL_TIM_Base_Start_IT(&htim6);

  /* Armar la recepcion serie por interrupcion: se pide 1 solo byte.
   * Cuando llegue, la HAL llama a HAL_UART_RxCpltCallback() y ahi se vuelve
   * a rearmar. Esto es lo que permite recibir de a un caracter sin bloquear. */
  HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
  //uint8_t msg_prueba[] = "HOLA UART4\r\n";
  //HAL_UART_Transmit(&huart4, msg_prueba, sizeof(msg_prueba) - 1, HAL_MAX_DELAY);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  //Display_SeleccionarDigito(0);
  //Display_EscribirPatron(SEG_A_BIT);
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

	  /* --- Fuente 1: pulsadores (polling con antirrebote) --- */
	  Evento_t evento_boton = Cronometro_ManejarPulsadores();

	      if (evento_boton.tipo != EVENTO_NINGUNO)
	      {
	          ProcesarEvento(evento_boton);
	      }

	      /* --- Fuente 2: tick de 1 segundo generado por la ISR de TIM6 --- */
	      if (evento_tick_pendiente)
	      {
	          evento_tick_pendiente = 0;   /* Consumir la bandera enseguida */
	          Evento_t evento_tick = {EVENTO_TICK_1S, 0};
	          ProcesarEvento(evento_tick);
	      }

	      /* --- Fuente 3: comando completo recibido por UART --- */
	      if (uart_mensaje_listo)
	      {
	          uart_mensaje_listo = 0;

	          /* Traducir el texto recibido a un evento del sistema.
	           * El cast quita el 'volatile' para poder pasarlo a las
	           * funciones de string de la libreria estandar. */
	          Evento_t evento_uart = Interpreter((char *)uart_buffer);

	          if (evento_uart.tipo != EVENTO_NINGUNO)
	          {
	              /* Comando reconocido: ejecutarlo y confirmar */
	              ProcesarEvento(evento_uart);
	              HAL_UART_Transmit(&huart4, (uint8_t *)"OK\r\n", 4, HAL_MAX_DELAY);
	          }
	          else
	          {
	              /* Comando desconocido o parametro fuera de rango */
	              HAL_UART_Transmit(&huart4, (uint8_t *)"ERROR\r\n", 7, HAL_MAX_DELAY);
	          }
	      }

	      /* --- Refresco del contenido del display ---
	       * Se hace aca (y no en la ISR) porque implica divisiones y modulos,
	       * que son operaciones caras para meter en una interrupcion. */
	      if (flag_actualizar_buffer)
	      {
	          flag_actualizar_buffer = 0;
	          Display_ActualizarBuffer(tiempo_restante);
	      }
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
  /* Se usa el oscilador INTERNO HSI de 16 MHz (no hace falta cristal externo)
   * y se lo multiplica con el PLL para llegar a 84 MHz:
   *
   *   16 MHz / PLLM(8) = 2 MHz  ->  x PLLN(84) = 168 MHz  ->  / PLLP(2) = 84 MHz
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
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK; /* El reloj sale del PLL */
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;  /* HCLK  = 84 MHz (CPU)  */
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;   /* PCLK1 = 42 MHz.
                                                       * OJO: los timers de APB1
                                                       * (como TIM6) reciben el
                                                       * doble, o sea 84 MHz.  */
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;   /* PCLK2 = 84 MHz        */

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief TIM6 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM6_Init(void)
{

  /* USER CODE BEGIN TIM6_Init 0 */

  /* USER CODE END TIM6_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM6_Init 1 */

  /* USER CODE END TIM6_Init 1 */
  /* CALCULO DE LA BASE DE TIEMPO:
   *   Reloj del timer = 84 MHz
   *   Prescaler = 83  ->  el divisor real es (83 + 1) = 84
   *                   ->  84 MHz / 84 = 1 MHz  ->  1 tick = 1 us
   *   Period    = 1999 -> cuenta (1999 + 1) = 2000 ticks = 2000 us = 2 ms
   *
   *   Resultado: interrupcion cada 2 ms.
   *   Con 4 digitos, cada uno se refresca cada 8 ms (~125 Hz), suficiente
   *   para que el ojo no vea parpadeo.
   */
  htim6.Instance = TIM6;
  htim6.Init.Prescaler = 83;
  htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim6.Init.Period = 1999;
  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim6) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM6_Init 2 */

  /* USER CODE END TIM6_Init 2 */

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
  /* Configuracion clasica "115200 8N1": 115200 baudios, 8 bits de datos,
   * sin paridad, 1 bit de stop. Es lo que espera por defecto cualquier
   * terminal serie (PuTTY, minicom, monitor de Arduino, etc.). */
  huart4.Instance = UART4;
  huart4.Init.BaudRate = 115200;
  huart4.Init.WordLength = UART_WORDLENGTH_8B;
  huart4.Init.StopBits = UART_STOPBITS_1;
  huart4.Init.Parity = UART_PARITY_NONE;
  huart4.Init.Mode = UART_MODE_TX_RX;   /* Transmite y recibe */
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

  /* Habilitar el reloj de cada puerto GPIO que se vaya a usar.
   * Si esto falta, los pines simplemente no responden (error clasico). */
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

  /* PC0 y PC2: salidas que forman el numero binario del digito a iluminar
   * (00, 01, 10, 11). Van a un decodificador 2 a 4 externo. */
  /*Configure GPIO pins : PC0_Pin PC2_Pin */
  GPIO_InitStruct.Pin = PC0_Pin|PC2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /* Pulsadores como entradas digitales simples (se leen por polling).
   * ATENCION: estan con GPIO_NOPULL, o sea sin resistencia interna. Eso
   * asume que la placa tiene pull-downs externos. Si no los tuviera, los
   * pines quedarian flotando y se leerian pulsaciones fantasma. */
  /*Configure GPIO pins : SW2_Pin SW1_Pin */
  GPIO_InitStruct.Pin = SW2_Pin|SW1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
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
/**
 * @brief Activa uno de los 4 digitos del display.
 * @param digito numero de 0 a 3.
 *
 * Saca el numero en binario por dos pines: el bit 0 va a PC0 y el bit 1 a PC2.
 * Ejemplo: digito=2 (binario 10) -> PC0 en bajo, PC2 en alto.
 */
void Display_SeleccionarDigito(uint8_t digito)
{


    HAL_GPIO_WritePin(PC0_GPIO_Port, PC0_Pin, (digito & 0x01) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(PC2_GPIO_Port, PC2_Pin, (digito & 0x02) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/**
 * @brief Enciende los segmentos indicados por el byte 'patron'.
 *
 * Recorre los 8 segmentos (A..G + punto) y para cada uno consulta si su bit
 * esta en 1 dentro del patron. Si esta, pone el pin en alto.
 */
void Display_EscribirPatron(uint8_t patron)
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
 * @brief Avanza un paso del multiplexado. Se llama cada 2 ms desde la ISR.
 *
 * En un display multiplexado hay UN solo juego de lineas de segmento para los
 * 4 digitos, asi que se enciende uno por vez muy rapido y la persistencia
 * retiniana hace que se vean los 4 prendidos a la vez.
 */
void Display_Refrescar(void)
{
    /* 1) Apagar todos los segmentos ANTES de cambiar de digito.
     *    Si no se hace, durante el instante de conmutacion el patron del
     *    digito viejo se ve tenuemente en el nuevo: es el efecto "ghosting". */
    Display_EscribirPatron(0x00);

    /* 2) Pasar al siguiente digito, volviendo a 0 despues del 3 */
    digito_actual = (digito_actual + 1) % CANTIDAD_DIGITOS;

    /* 3) Habilitar ese digito y escribirle su patron */
    Display_SeleccionarDigito(digito_actual);
    Display_EscribirPatron(display_buffer[digito_actual]);
}

/**
 * @brief Callback de la HAL que se ejecuta cada vez que un timer desborda.
 *
 * Esta es LA interrupcion del sistema, dispara cada 2 ms. Es una funcion
 * "weak" de la HAL que aca se redefine. Hace solo trabajo corto: nada de
 * divisiones largas, ni esperas, ni envios bloqueantes por UART.
 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    /* Verificar cual timer interrumpio: si mañana se agrega otro timer,
     * este callback se comparte entre todos. */
    if (htim->Instance == TIM6)
    {
        /* --- Tarea A: multiplexar el display --- */
        Display_Refrescar();

        if (buzzer_activo)
        {
            HAL_GPIO_TogglePin(BUZZ_GPIO_Port, BUZZ_Pin);
        }

        /* --- Tarea C: derivar la base de 1 segundo ---
         * Solo se cuenta mientras el temporizador corre. Al pausar, el
         * sub-contador se congela; al arrancar de nuevo, ProcesarEvento()
         * lo pone en cero para que el primer segundo sea completo. */
        if (estado_actual == ESTADO_EJECUTANDO)
        {
            contador_2ms_seg++;
            if (contador_2ms_seg >= 500)   /* 500 x 2 ms = 1 s */
            {
                contador_2ms_seg = 0;
                evento_tick_pendiente = 1; /* Avisar al main, no procesar aca */
            }
        }
    }
}

void Display_ActualizarBuffer(uint32_t tiempo_seg)
{
	    /* Descomponer los segundos totales en minutos y segundos */
		uint32_t minutos = tiempo_seg / 60;
	    uint32_t segs = tiempo_seg % 60;

	    /* Y cada uno en sus cifras de decenas y unidades */
	    uint8_t min_dec = (uint8_t)(minutos / 10);
	    uint8_t min_uni = (uint8_t)(minutos % 10);
	    uint8_t seg_dec = (uint8_t)(segs / 10);
	    uint8_t seg_uni = (uint8_t)(segs % 10);

	    /* Convertir cada cifra a su patron de segmentos mirando la tabla.
	     * El punto decimal se agrega haciendo OR con SEG_DP_BIT sobre el
	     * digito 2, que es el que separa minutos de segundos. */
	    /* D3 D2 D1 D0 -> MM . SS ; el punto va en D2 (unidad de minutos) */
	    display_buffer[3] = patrones[min_dec];
	    display_buffer[2] = patrones[min_uni] | SEG_DP_BIT;
	    display_buffer[1] = patrones[seg_dec];
	    display_buffer[0] = patrones[seg_uni];
}


uint8_t Boton_NuevaPulsacion(Boton_t *boton)
{

    GPIO_PinState estado_actual = HAL_GPIO_ReadPin(boton->puerto, boton->pin);
    uint8_t pulsado = 0;

    /* Hubo cambio de nivel Y ya paso la ventana de antirrebote */
    if ((estado_actual != boton->estado_anterior) &&
        ((HAL_GetTick() - boton->ultimo_cambio) > DEBOUNCE_MS))
    {
        /* Registrar el cambio como valido */
        boton->ultimo_cambio = HAL_GetTick();
        boton->estado_anterior = estado_actual;


        /* Solo interesa el flanco de subida (boton apretado, no soltado) */
        if (estado_actual == GPIO_PIN_SET)
        {
            pulsado = 1;
        }
    }
    return pulsado;
}

Evento_t Cronometro_ManejarPulsadores(void)
{
    Evento_t evento = {EVENTO_NINGUNO, 0};   /* Por defecto, no paso nada */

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

/**
 * Callback que la HAL invoca cada vez que llega UN byte por UART.
 *
 * Arma el comando caracter por caracter dentro de uart_buffer[]. Cuando
 * detecta un fin de linea ('\n' o '\r') cierra la cadena y avisa al main
 * con la bandera uart_mensaje_listo. El parseo del comando NO se hace aca:
 * la interrupcion tiene que terminar rapido.
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == UART4)
    {
        uint8_t byte = uart_byte_rx;

        if (byte == '\n' || byte == '\r')
        {
            /* Mensaje completo: lo cerramos con '\0' y avisamos al main() */
            if (uart_indice > 0)
            {
                uart_buffer[uart_indice] = '\0';
                uart_mensaje_listo = 1;
            }
            uart_indice = 0;
        }
        else
        {
            /* Guardar el byte si hay lugar, dejando espacio para el '\0' final */
            if (uart_indice < (UART_BUFFER_SIZE - 1))
            {
                uart_buffer[uart_indice] = byte;
                uart_indice++;
            }
            /* Si no hay lugar, se descarta el byte silenciosamente
             * (protección contra desborde de buffer) */
        }

        /* Rearmar la recepción para el próximo byte */
        HAL_UART_Receive_IT(&huart4, (uint8_t *)&uart_byte_rx, 1);
    }
}

void ProcesarEvento(Evento_t evento)
{
	switch (evento.tipo)
	    {
	        /* Boton START/PAUSE: alterna entre correr y pausar */
	        case EVENTO_START_PAUSE:
	            if (estado_actual == ESTADO_DETENIDO || estado_actual == ESTADO_PAUSADO)
	            {
	                estado_actual = ESTADO_EJECUTANDO;
	                /* Reiniciar el sub-contador para que el primer segundo
	                 * despues de arrancar dure un segundo completo */
	                contador_2ms_seg = 0;
	            }
	            else if (estado_actual == ESTADO_EJECUTANDO)
	            {
	                estado_actual = ESTADO_PAUSADO;
	            }
	            /* en ESTADO_ALARMA, START_PAUSE no tiene efecto */
	            break;

	        /* Boton RESET: vuelve al valor cargado y calla la alarma.
	         * Solo se acepta desde PAUSADO o ALARMA, para que no se pueda
	         * borrar la cuenta por accidente mientras esta corriendo. */
	        case EVENTO_RESET:
	            if (estado_actual == ESTADO_PAUSADO || estado_actual == ESTADO_ALARMA)
	            {
	                estado_actual = ESTADO_DETENIDO;
	                tiempo_restante = tiempo_configurado;  /* recuperar el valor del SET */
	                Buzzer_Apagar();
	                flag_actualizar_buffer = 1;            /* refrescar pantalla */
	            }
	            /* en ESTADO_DETENIDO, sin efecto (ya está en reposo) */
	            /* en ESTADO_EJECUTANDO, se ignora (hay que pausar primero) */
	            break;

	        /* Comando "SET n": carga un tiempo nuevo. Se guarda en dos
	         * variables: 'tiempo_configurado' es el original (no se toca mas,
	         * sirve para el RESET) y 'tiempo_restante' es el que se descuenta. */
	        case EVENTO_SET:
	            if (estado_actual == ESTADO_DETENIDO)
	            {
	                tiempo_configurado = evento.dato;
	                tiempo_restante = evento.dato;
	                flag_actualizar_buffer = 1;
	            }
	            /* en EJECUTANDO, PAUSADO o ALARMA, se ignora */
	            break;

	        /* Paso un segundo: descontar y, si llego a cero, disparar la alarma */
	        case EVENTO_TICK_1S:
	            if (estado_actual == ESTADO_EJECUTANDO)
	            {
	                if (tiempo_restante > 0)
	                {
	                    tiempo_restante--;
	                    flag_actualizar_buffer = 1;   /* pedir refresco del display */
	                }

	                if (tiempo_restante == 0)
	                {
	                    estado_actual = ESTADO_ALARMA;
	                    Buzzer_Encender();
	                    HAL_UART_Transmit(&huart4, (uint8_t *)"ALARM\r\n", 7, HAL_MAX_DELAY);
	                }
	            }
	            break;

	        case EVENTO_STATUS:
	            ResponderStatus();
	            break;

	        case EVENTO_NINGUNO:
	        default:
	            break;
	    }
}


Evento_t Interpreter(char *comando_str)
{
    Evento_t evento = {EVENTO_NINGUNO, 0};

    if (strcasecmp(comando_str, "START") == 0)
    {
        evento.tipo = EVENTO_START_PAUSE;
    }
    /* NOTA: START y PAUSE generan exactamente el mismo evento, que es un
     * toggle. O sea que mandar "START" con el temporizador ya corriendo lo
     * PAUSA.*/
    else if (strcasecmp(comando_str, "PAUSE") == 0)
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
    /* SET lleva parametro, asi que se compara solo los 3 primeros caracteres
     * (strncasecmp) en vez de la cadena completa. */
    else if (strncasecmp(comando_str, "SET", 3) == 0)
    {
        int minutos, segs_arg, valor_directo;

        /* Intentar primero el formato MM.SS (ej: SET 01.30) */
        if (sscanf(comando_str, "%*s %d.%d", &minutos, &segs_arg) == 2)
        {
            if (minutos >= 0 && minutos <= 99 && segs_arg >= 0 && segs_arg <= 59)
            {
                evento.tipo = EVENTO_SET;
                evento.dato = (uint32_t)(minutos * 60 + segs_arg);
            }else
            {
            	evento.tipo = EVENTO_NINGUNO;
            }
            /* fuera de rango: evento queda en EVENTO_NINGUNO -> ERROR */
        }
        /* Si no matcheó MM.SS, probar el formato de segundos totales (ej: SET 90) */
        //else if (sscanf(comando_str, "%*s %d", &valor_directo) == 1)
        //{
        //    if (valor_directo >= 0 && valor_directo <= 5999)
        //    {
        //        evento.tipo = EVENTO_SET;
        //        evento.dato = (uint32_t)valor_directo;
        //    }
        //}
        /* si ninguno de los dos formatos matcheó: EVENTO_NINGUNO -> ERROR */
    }
    return evento;
}

/**
 * @brief Convierte segundos a una cadena "MM.SS" para mandar por UART.
 * @param buffer_salida el llamador debe reservar al menos 6 bytes.
 *
 * El "%02lu" rellena con cero a la izquierda: 5 segundos sale como "05".
 */
void Tiempo_FormatoMMSS(uint32_t tiempo_seg, char *buffer_salida)
{
    uint32_t minutos = tiempo_seg / 60;
    uint32_t segs = tiempo_seg % 60;

    /* buffer_salida debe tener espacio para al menos 6 caracteres: "MM.SS\0" */
    sprintf(buffer_salida, "%02lu.%02lu", (unsigned long)minutos, (unsigned long)segs);
}

/**
 *Responde al comando STATUS por UART.
 *
 * Arma una linea del tipo "RUNNING 02.35\r\n" con el estado y el tiempo que
 * queda, y la transmite. Se usa HAL_UART_Transmit (bloqueante), pero como el
 * display se refresca por interrupcion, la pantalla no se ve afectada.
 */
void ResponderStatus(void)
{
    char tiempo_str[8];
    char respuesta[24];

    Tiempo_FormatoMMSS(tiempo_restante, tiempo_str);

    switch (estado_actual)
    {
        case ESTADO_DETENIDO:
            sprintf(respuesta, "STOPPED %s\r\n", tiempo_str);
            break;
        case ESTADO_EJECUTANDO:
            sprintf(respuesta, "RUNNING %s\r\n", tiempo_str);
            break;
        case ESTADO_PAUSADO:
            sprintf(respuesta, "PAUSED %s\r\n", tiempo_str);
            break;
        case ESTADO_ALARMA:
            sprintf(respuesta, "ALARM %s\r\n", tiempo_str);
            break;
        default:
            sprintf(respuesta, "UNKNOWN\r\n");
            break;
    }

    HAL_UART_Transmit(&huart4, (uint8_t *)respuesta, strlen(respuesta), HAL_MAX_DELAY);
}

/**
 *
 * No toca el pin directamente: solo levanta la bandera. Quien genera el tono
 * es la ISR de TIM6, conmutando el pin cada 2 ms (250 Hz).
 */
void Buzzer_Encender(void)
{
    buzzer_activo = 1;
}

/**
 * Ademas de bajar la bandera, fuerza el pin a nivel bajo. Esto es necesario
 * porque si se cortara justo cuando el toggle lo dejo en alto, el pin
 * quedaria energizado permanentemente (consumo inutil y posible zumbido).
 */
void Buzzer_Apagar(void)
{
    buzzer_activo = 0;
    HAL_GPIO_WritePin(BUZZ_GPIO_Port, BUZZ_Pin, GPIO_PIN_RESET);
}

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

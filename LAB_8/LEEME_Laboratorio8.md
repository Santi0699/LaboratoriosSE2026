# Laboratorio 8 — FSM gráfica y control de acceso en FPGA (DE0-Nano)

Quartus II 13.0 SP1 · ModelSim-Altera 10.1d · VHDL-93 · EP4CE22F17C6

## Archivos

| Archivo | Hito | Contenido |
|---|---|---|
| `sincronizador_2ff.vhd` | 1, 5 | Sincronizador de 2 FF (provisto por la cátedra) |
| `detector_flanco.vhd` | 1, 5 | Detector de flanco ascendente → pulso de 1 ciclo |
| `cambiar_led.vhd` | 1 | Top del Hito 1: LED0 conmuta una vez por pulsación de KEY1 |
| `tb_detector_flanco.vhd` | 1 | Testbench del pulso (cantidad y ancho de pulsos) |
| `tb_cambiar_led.vhd` | 1 | Testbench de LED0 (nivel y cantidad de conmutaciones) |
| `fsm_acceso.smf` | 3 | FSM gráfica (State Machine Editor) |
| `fsm_acceso.vhd` | 3 | HDL generado a partir del `.smf` |
| `tb_fsm_acceso.vhd` | 4 | Testbench de la FSM aislada (74 comprobaciones) |
| `comparador_codigo.vhd` | 5 | Comparación de SW[3..0] con 1010 (fuera de la FSM) |
| `control_acceso_top.vhd` | 5 | Top-level estructural |
| `tb_control_acceso_top.vhd` | extra | Testbench del sistema integrado |
| `Laboratorio8.qpf/.qsf/.sdc` | 5, 6 | Proyecto, pines DE0-Nano y restricción de reloj |
| `sim_hito1.do`, `sim_fsm.do`, `sim_top.do` | 1, 4 | Macros de ModelSim (compilan, cargan ondas y corren) |

Todos los testbenches se ejecutaron sin errores; la prueba con error forzado reporta el error esperado.

---

## HITO 1 — Sincronización y detección de pulsación

**1. Sincronizador.** Sus dos registros son `etapa1` y `etapa2`, ambos con el reloj común `clk` (CLOCK_50); la salida es `salida_sync = etapa2`.
Se usan dos etapas porque KEY1 cambia en cualquier momento respecto del reloj: si cambia dentro de la ventana de setup/hold, `etapa1` puede quedar metaestable. La segunda etapa le da un ciclo completo (20 ns) para resolverse antes de que el valor llegue al resto de la lógica, con lo que la probabilidad de propagar metaestabilidad (MTBF) se vuelve despreciable. El costo es una latencia de 2 ciclos.

**2. Detector y registro de LED0.** Se invierte KEY1 (pasa a activo en alto), se sincroniza y se detecta el flanco ascendente:

`pulso = entrada_sync AND NOT q_prev AND NOT reset`, donde `q_prev` es la entrada del ciclo anterior.

El registro de LED0 es un flip-flop T: `if reset then led <= '0' elsif pulso = '1' then led <= not led`.
Reset: KEY0 invertido y sincronizado. En `q_prev` el valor inicial es `'1'` y durante el reset sigue a la entrada, así no aparece un pulso espurio al arrancar ni al liberar el reset con KEY1 apretado.

**3. Testbench.** `tb_detector_flanco` cuenta pulsos y verifica que cada pulso dure un ciclo. `tb_cambiar_led` verifica LED0 y cuenta sus conmutaciones. Esto permite detectar un LED que oscila mientras se mantiene presionado, aunque coincida con el valor esperado en el instante de muestreo. Casos: una pulsación, pulsación mantenida (50 ciclos), liberación, dos pulsaciones sucesivas y pulsación cubierta por el reset. Todos los cambios ocurren a +3, +7, +11… ns del flanco, nunca sobre él.

**4. Placa:** ver “Pasos en Quartus”.

---

## HITO 2 — Especificación de la FSM

**1. Estados y salidas (Moore).**

| Estado | Significado | LED0 | LED1 | LED2 |
|---|---|---|---|---|
| ESPERA (reset) | sin validación desde el reset | 1 | 0 | 0 |
| ACEPTADO | última validación correcta | 0 | 1 | 0 |
| RECHAZADO | última validación incorrecta | 0 | 0 | 1 |

Conviene **Moore**: las salidas indican *el resultado guardado* y deben depender solo del estado. En una Mealy los LED dependerían de las entradas (`codigo_ok`, `validar`) y cambiarían al mover los SW o durante el pulso de validación. Eso es justamente lo que el enunciado prohíbe. Las salidas Moore son también estables durante todo el ciclo.

**2. Entradas lógicas vs. recursos físicos.**

| Entrada lógica de la FSM | Origen físico | Tratamiento |
|---|---|---|
| `reset` (síncrono, activo alto) | KEY0 (activo bajo) | NOT + sincronizador |
| `validar` (pulso de 1 ciclo) | KEY1 (activo bajo) | NOT + sincronizador + detector de flanco |
| `codigo_ok` (1 bit) | SW[3..0] | comparador `SW = "1010"` |
| `clock` | CLOCK_50 | directo |

La comparación con 1010 se hace **fuera de la FSM** (bloque `comparador_codigo`). La FSM queda con una sola entrada de datos de 1 bit, es independiente del código (se cambia con un generic sin tocar el diagrama) y las condiciones del diagrama quedan simples (`validar & codigo_ok`).

**3. Diagrama de estados**

```
                        reset=1 (desde cualquier estado, prioridad máxima)
                                   │
                                   ▼
                          ┌──────────────────┐
              ~validar ─► │      ESPERA      │
                (lazo)    │  LED0=1 1=0 2=0  │
                          └──────────────────┘
       validar & codigo_ok  │              │  validar & ~codigo_ok
                            ▼              ▼
   ┌──────────────────┐  validar & ~codigo_ok  ┌──────────────────┐
   │     ACEPTADO     │ ─────────────────────► │    RECHAZADO     │
   │  LED0=0 1=1 2=0  │ ◄───────────────────── │  LED0=0 1=0 2=1  │
   └──────────────────┘  validar & codigo_ok   └──────────────────┘
     lazo: ~validar |                            lazo: ~validar |
       (validar & codigo_ok)                       (validar & ~codigo_ok)
```

**Tabla completa de transiciones** (X = indistinto)

| Estado actual | reset | validar | codigo_ok | Próximo estado | Salidas (L0 L1 L2) del estado actual |
|---|---|---|---|---|---|
| cualquiera | 1 | X | X | ESPERA | — |
| ESPERA | 0 | 0 | X | ESPERA | 1 0 0 |
| ESPERA | 0 | 1 | 1 | ACEPTADO | 1 0 0 |
| ESPERA | 0 | 1 | 0 | RECHAZADO | 1 0 0 |
| ACEPTADO | 0 | 0 | X | ACEPTADO | 0 1 0 |
| ACEPTADO | 0 | 1 | 1 | ACEPTADO | 0 1 0 |
| ACEPTADO | 0 | 1 | 0 | RECHAZADO | 0 1 0 |
| RECHAZADO | 0 | 0 | X | RECHAZADO | 0 0 1 |
| RECHAZADO | 0 | 1 | 1 | ACEPTADO | 0 0 1 |
| RECHAZADO | 0 | 1 | 0 | RECHAZADO | 0 0 1 |

No hay transición a ESPERA salvo por reset. El reset es síncrono: se evalúa antes que cualquier otra condición.

**4. ¿Por qué cambiar SW sin validar no cambia los LED?** El resultado es el **dato memorizado** de la última validación, no el estado actual de los interruptores. Con `validar = 0` todas las transiciones son lazos, así que `codigo_ok` no tiene efecto. Como la FSM es Moore, los LED tampoco dependen combinacionalmente del código. Si cambiaran, el sistema indicaría “aceptado” a cualquiera que pusiera 1010 sin pulsar KEY1, o perdería el registro de un rechazo.

---

## HITO 3 — Construcción gráfica

`fsm_acceso.smf` ya tiene los 3 estados, las 8 transiciones, las salidas y el reset síncrono. Para hacerlo vos en clase:

1. **File > New > State Machine File**. Guardar como `fsm_acceso.smf`.
2. **Tools > State Machine Wizard** → *Create a new state machine design*. Reset: **Synchronous**, **Active-high**. Registrar salidas: No (Moore combinacional desde el estado).
3. **Transitions**: estados `ESPERA`, `ACEPTADO`, `RECHAZADO`; entradas `validar`, `codigo_ok`; cargar las condiciones de la tabla (sintaxis Verilog: `validar & ~codigo_ok`, `~validar | (validar & codigo_ok)`).
4. **Outputs**: `led_espera`, `led_aceptado`, `led_rechazado`, tipo *Combinational*. **Action**: un valor por estado según la tabla.
5. Verificar que **ESPERA** esté marcado como estado de reset (doble clic en el estado → *Reset state*).
6. **Tools > Generate HDL File > VHDL** → sobrescribe `fsm_acceso.vhd`.

En el HDL generado:
- **Registro de estado**: `PROCESS (clock, reg_fstate)` con `fstate <= reg_fstate` en el flanco.
- **Lógica de transición**: proceso combinacional `PROCESS (fstate, reset, validar, codigo_ok)`, que asigna `reg_fstate` (el reset entra acá, por eso es síncrono).
- **Lógica de salida**: asignaciones de `led_*` dentro de cada `WHEN estado =>`, que solo dependen de `fstate` (Moore).

---

## HITO 4 — Simulación de la FSM

En ModelSim: `cd` a la carpeta del proyecto, después `do sim_fsm.do`.

Casos cubiertos: reset desde los 3 estados (con `validar=1`, para comprobar la prioridad), código correcto e incorrecto, cambios de `codigo_ok` sin validar en los 3 estados, las 6 combinaciones de nueva validación (estado × correcto/incorrecto) y `validar` mantenido varios ciclos con un cambio de código en medio.

Entradas a +2 ns del flanco; verificación a +1 ns del flanco siguiente. Al terminar: `FIN tb_fsm_acceso: 74 comprobaciones, 0 errores.`

**Error intencional:** `do sim_fsm.do error`. Aparece en Transcript `** Error: ERROR [FORZADO: ...]` y el reporte final con `1 ERROR(ES)`. En Wave se ve que `fstate = RECHAZADO` mientras se esperaba ACEPTADO. Luego se vuelve a correr `do sim_fsm.do` (generic en `false`). Por eso el reporte final cuenta errores: el mensaje de fin por sí solo no prueba nada.

**Validación mantenida:** la FSM aislada reevalúa en cada ciclo con `validar=1`. Es consistente con la tabla: queda en el estado que indica `codigo_ok` del ciclo. En el sistema real esto no ocurre porque el detector entrega un solo ciclo.

---

## HITO 5 — Integración jerárquica

**Esquema de interconexión**

```
CLOCK_50 ─────────────┬───────────────────┬────────────────────┬──────────────┐
                      │clk                │clk                 │clk           │clock
KEY(1)─[NOT]─key1_inv─►[sincronizador_2ff]─key1_sync─►[detector_flanco]─validar─►┐
                      u_sync_validar               u_detector  ▲reset   │ [fsm_acceso]  ├─led_espera───► LED(0)
KEY(0)─[NOT]─key0_inv─►[sincronizador_2ff]─reset_sync──────────┴────────►reset  u_fsm  ├─led_aceptado─► LED(1)
                      u_sync_reset                                       │       ├─led_rechazado► LED(2)
SW(3..0)─────────────►[comparador_codigo "1010"]──codigo_ok─────────────►┘
                      u_comparador                                     LED(7..3) = '0'
```

| Bloque | Entradas | Salidas |
|---|---|---|
| sincronizador_2ff (×2) | clk, entrada_async | salida_sync |
| detector_flanco | clk, reset, entrada_sync | pulso (= validar) |
| comparador_codigo | codigo[3..0] (generic CODIGO_AUTORIZADO) | codigo_ok |
| fsm_acceso | clock, reset, validar, codigo_ok | led_espera, led_aceptado, led_rechazado |

Top: `control_acceso_top.vhd` (VHDL estructural con `component`). En **Assignments > Settings > General** debe figurar `control_acceso_top` como única entidad top.
**Processing > Start > Start Analysis & Synthesis**, luego **Tools > Netlist Viewers > RTL Viewer**: se ven las 5 instancias y `u_fsm` aparece como bloque de máquina de estados (doble clic → **State Machine Viewer** con los 3 estados). **Technology Map Viewer**: LUTs y registros reales (unos 8 FF: 4 de sincronización, 1 del detector y 3 de estado one-hot).

---

## HITO 6 — Placa

Los pines ya están en el `.qsf` (tabla oficial DE0-Nano):

| Señal | Pin | Señal | Pin |
|---|---|---|---|
| CLOCK_50 | R8 | LED[0] | A15 |
| KEY[0] | J15 | LED[1] | A13 |
| KEY[1] | E1 | LED[2] | B13 |
| SW[0] | M1 | LED[3] | A11 |
| SW[1] | T8 | LED[4] | D1 |
| SW[2] | B9 | LED[5] | F3 |
| SW[3] | M15 | LED[6], LED[7] | B1, L3 |

Revisalos en **Assignments > Pin Planner** contra la hoja de la cátedra. Después **Processing > Start Compilation** → **Tools > Programmer** → Hardware Setup: *USB-Blaster* → `output_files/Laboratorio8.sof` → **Start**.

Prueba: KEY0 → solo LED0 · SW=1010 + KEY1 → LED1 · cambiar SW sin pulsar → no cambia · SW=1011/0000/0101 + KEY1 → LED2 · desde LED2, 1010 + KEY1 → LED1 · validaciones repetidas desde aceptado y rechazado.

---

## Preguntas de análisis

**Acondicionamiento, sincronización y detección de flanco.** El *acondicionamiento eléctrico* (Schmitt trigger, pull-up) da niveles lógicos limpios y transiciones rápidas sin rebotes ni oscilaciones en la zona de umbral: es analógico. La *sincronización* lleva una señal asíncrona al dominio de CLOCK_50 y reduce la probabilidad de metaestabilidad: es temporal. La *detección de flanco* convierte un nivel (pulsador presionado) en un evento de un ciclo: es lógica. El Schmitt trigger no reemplaza al sincronizador porque una transición limpia igual puede ocurrir dentro de la ventana de setup/hold del flip-flop. El problema es *cuándo* cambia la señal respecto del reloj, no *cómo* cambia.

**¿Por qué el pulso de validación dura un ciclo?** La FSM evalúa `validar` en cada flanco (cada 20 ns). Una pulsación humana dura ~100 ms = 5 millones de ciclos. Con un nivel en vez de un pulso, la FSM validaría millones de veces y el resultado seguiría al código mientras se mantiene KEY1, en lugar de reflejar una sola validación por pulsación.

**¿Por qué se puede leer SW directamente?** Porque el código se fija antes de pulsar KEY1 y queda estable. Cuando llega `validar`, ya pasaron muchos ciclos desde el último cambio y `codigo_ok` es estable, así que no hay violación de setup/hold. Si los SW cambiaran durante la validación, el registro de estado podría violar setup/hold y quedar metaestable. También podría muestrear una mezcla de bits viejos y nuevos (incoherencia de bus): el comparador vería un código transitorio que no es ni el viejo ni el nuevo, con aceptaciones o rechazos falsos. Se necesitaría un registro de captura sincronizado, un handshake o un código Gray.

**¿Qué guarda la FSM y por qué sus salidas no dependen inmediatamente del código?** Guarda el resultado de la última validación (o “sin validación” tras el reset): 3 estados, es decir, la historia relevante. Si las salidas dependieran del código, los LED mostrarían si los SW actuales son correctos, no el resultado de la validación. Se perdería la memoria y la función de control de acceso.

**Diagrama gráfico, HDL generado y circuito sintetizado.** El diagrama (`.smf`) es la especificación de comportamiento: estados, transiciones y salidas. El HDL generado es su traducción textual a VHDL, que se puede simular y sintetizar (procesos de registro, transición y salida). El circuito sintetizado es la implementación física en LUTs y flip-flops del Cyclone IV. Quartus elige la codificación (por defecto one-hot, 3 FF) y optimiza la lógica, así que la estructura no se corresponde 1:1 con el código.

**¿Por qué los LED permiten observar los estados aunque la FSM use CLOCK_50?** Las salidas Moore solo cambian cuando cambia el estado, y el estado solo cambia ante un pulso de validación o un reset, que son eventos humanos espaciados. Entre eventos, los LED quedan fijos durante segundos, aunque la FSM se reevalúe 50 millones de veces por segundo. Un sistema cuyas salidas cambiaran en cada ciclo no podría observarse a simple vista.

---

## Pasos en Quartus (resumen)

1. Abrir `Laboratorio8.qpf` (si la versión del proyecto pide actualizar, aceptar).
2. **Hito 1 en placa:** Files → clic derecho en `cambiar_led.vhd` → *Set as Top-Level Entity* → Start Compilation → Programmer. Presionar KEY1: LED0 conmuta una vez. KEY0: lo apaga.
3. **Hito 5/6:** *Set as Top-Level Entity* en `control_acceso_top.vhd` → compilar → programar.
4. Simulación: **Tools > Run Simulation Tool > RTL Simulation** (NativeLink, testbench `tb_fsm_acceso`), o abrir ModelSim, `cd` a la carpeta y correr las macros `.do`.

**Si Quartus 13.0 no abre el `.smf`** (fue escrito a mano con el formato de Quartus): crealo de nuevo con el wizard (Hito 3), con los mismos nombres de puertos y estados, y generá el HDL. El resto del proyecto no cambia.
**Si al compilar aparece un error de entidad duplicada `fsm_acceso`:** quitá `fsm_acceso.smf` de *Project > Add/Remove Files* (dejá el `.vhd` generado) o al revés.

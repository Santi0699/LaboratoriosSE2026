-- ============================================================================
-- fsm_acceso.vhd
-- HDL equivalente al generado por Quartus (State Machine Editor ->
-- Tools > Generate HDL File > VHDL) a partir de fsm_acceso.smf.
-- Al regenerarlo desde el editor grafico Quartus sobrescribe este archivo con
-- un codigo de la misma estructura y comportamiento.
--
-- FSM Moore de 3 estados, reset sincrono activo en alto.
--   (1) Registro de estado ....... proceso sensible a clock  (fstate)
--   (2) Logica de transicion ..... proceso combinacional     (reg_fstate)
--   (3) Logica de salida ......... dentro del proceso combinacional, depende
--                                  solo de fstate (Moore)
-- ============================================================================
LIBRARY ieee;
USE ieee.std_logic_1164.all;

ENTITY fsm_acceso IS
    PORT (
        reset         : IN  STD_LOGIC := '0';
        clock         : IN  STD_LOGIC;
        validar       : IN  STD_LOGIC := '0';
        codigo_ok     : IN  STD_LOGIC := '0';
        led_espera    : OUT STD_LOGIC;
        led_aceptado  : OUT STD_LOGIC;
        led_rechazado : OUT STD_LOGIC
    );
END fsm_acceso;

ARCHITECTURE BEHAVIOR OF fsm_acceso IS
    TYPE type_fstate IS (ESPERA,ACEPTADO,RECHAZADO);
    SIGNAL fstate : type_fstate;
    SIGNAL reg_fstate : type_fstate;
BEGIN
    -- (1) Registro de estado
    PROCESS (clock,reg_fstate)
    BEGIN
        IF (clock='1' AND clock'event) THEN
            fstate <= reg_fstate;
        END IF;
    END PROCESS;

    -- (2) Logica de proximo estado + (3) logica de salida
    PROCESS (fstate,reset,validar,codigo_ok)
    BEGIN
        IF (reset='1') THEN
            reg_fstate <= ESPERA;
            led_espera <= '1';
            led_aceptado <= '0';
            led_rechazado <= '0';
        ELSE
            led_espera <= '0';
            led_aceptado <= '0';
            led_rechazado <= '0';
            CASE fstate IS
                WHEN ESPERA =>
                    IF (NOT((validar = '1'))) THEN
                        reg_fstate <= ESPERA;
                    ELSIF (((validar = '1') AND (codigo_ok = '1'))) THEN
                        reg_fstate <= ACEPTADO;
                    ELSIF (((validar = '1') AND NOT((codigo_ok = '1')))) THEN
                        reg_fstate <= RECHAZADO;
                    -- Inserting 'else' block to prevent latch inference
                    ELSE
                        reg_fstate <= ESPERA;
                    END IF;

                    led_espera <= '1';

                    led_aceptado <= '0';

                    led_rechazado <= '0';
                WHEN ACEPTADO =>
                    IF ((NOT((validar = '1')) OR ((validar = '1') AND (codigo_ok = '1')))) THEN
                        reg_fstate <= ACEPTADO;
                    ELSIF (((validar = '1') AND NOT((codigo_ok = '1')))) THEN
                        reg_fstate <= RECHAZADO;
                    -- Inserting 'else' block to prevent latch inference
                    ELSE
                        reg_fstate <= ACEPTADO;
                    END IF;

                    led_espera <= '0';

                    led_aceptado <= '1';

                    led_rechazado <= '0';
                WHEN RECHAZADO =>
                    IF ((NOT((validar = '1')) OR ((validar = '1') AND NOT((codigo_ok = '1'))))) THEN
                        reg_fstate <= RECHAZADO;
                    ELSIF (((validar = '1') AND (codigo_ok = '1'))) THEN
                        reg_fstate <= ACEPTADO;
                    -- Inserting 'else' block to prevent latch inference
                    ELSE
                        reg_fstate <= RECHAZADO;
                    END IF;

                    led_espera <= '0';

                    led_aceptado <= '0';

                    led_rechazado <= '1';
                WHEN OTHERS =>
                    led_espera <= 'X';
                    led_aceptado <= 'X';
                    led_rechazado <= 'X';
                    report "Reach undefined state";
            END CASE;
        END IF;
    END PROCESS;
END BEHAVIOR;

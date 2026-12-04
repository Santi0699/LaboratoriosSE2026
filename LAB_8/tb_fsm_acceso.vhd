-- ============================================================================
-- tb_fsm_acceso.vhd  (HITO 4 - simulacion de la FSM aislada)
-- Estimula directamente las entradas logicas (reset, validar, codigo_ok),
-- sin pulsadores ni sincronizadores. Las entradas cambian 2 ns despues del
-- flanco y las salidas se verifican 1 ns despues del flanco siguiente.
--
-- Prueba de error intencional: poner FORZAR_ERROR = true (en el generic o con
-- "vsim -gFORZAR_ERROR=true tb_fsm_acceso"), observar el ERROR en Transcript
-- y Wave, y luego restaurar a false.
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity tb_fsm_acceso is
    generic (FORZAR_ERROR : boolean := false);
end entity tb_fsm_acceso;

architecture sim of tb_fsm_acceso is
    constant T : time := 20 ns;

    signal clock         : std_logic := '0';
    signal reset         : std_logic := '1';
    signal validar       : std_logic := '0';
    signal codigo_ok     : std_logic := '0';
    signal led_espera    : std_logic;
    signal led_aceptado  : std_logic;
    signal led_rechazado : std_logic;
    signal fin           : boolean := false;

    -- Atajos para los valores esperados de los LED (espera, aceptado, rechazado)
    constant ESP : std_logic_vector(2 downto 0) := "100";
    constant ACE : std_logic_vector(2 downto 0) := "010";
    constant REC : std_logic_vector(2 downto 0) := "001";
begin

    clock <= not clock after T/2 when not fin else '0';

    u_dut : entity work.fsm_acceso
        port map (
            reset => reset, clock => clock, validar => validar, codigo_ok => codigo_ok,
            led_espera => led_espera, led_aceptado => led_aceptado, led_rechazado => led_rechazado
        );

    estimulos : process
        variable errores : integer := 0;
        variable n_pruebas : integer := 0;

        -- Aplica entradas, espera el flanco, deja 1 ns y compara las salidas.
        procedure ciclo (rst, val, cod : std_logic;
                         esperado      : std_logic_vector(2 downto 0);
                         msg           : string) is
            variable obtenido : std_logic_vector(2 downto 0);
        begin
            reset <= rst; validar <= val; codigo_ok <= cod;
            wait until rising_edge(clock);
            wait for 1 ns;
            obtenido := led_espera & led_aceptado & led_rechazado;
            n_pruebas := n_pruebas + 1;
            assert obtenido = esperado
                report "ERROR [" & msg & "]: LED(esp,ace,rec) = "
                     & std_logic'image(obtenido(2)) & std_logic'image(obtenido(1))
                     & std_logic'image(obtenido(0))
                severity error;
            if obtenido /= esperado then
                errores := errores + 1;
            end if;
            wait for 1 ns;   -- las entradas siguientes cambian a +2 ns del flanco
        end procedure;

        -- Lleva la FSM a un estado conocido de partida
        procedure ir_a_espera is
        begin
            ciclo('1','0','0', ESP, "preparacion: reset");
            ciclo('0','0','0', ESP, "preparacion: espera");
        end procedure;
        procedure ir_a_aceptado is
        begin
            ir_a_espera;
            ciclo('0','1','1', ACE, "preparacion: aceptado");
            ciclo('0','0','0', ACE, "preparacion: aceptado estable");
        end procedure;
        procedure ir_a_rechazado is
        begin
            ir_a_espera;
            ciclo('0','1','0', REC, "preparacion: rechazado");
            ciclo('0','0','0', REC, "preparacion: rechazado estable");
        end procedure;
    begin
        wait for 2 ns;

        -- ---------------- Reset desde cada estado (con validar activo: prioridad)
        ir_a_espera;
        ciclo('1','1','1', ESP, "R1 reset desde ESPERA (validar=1, codigo_ok=1)");
        ciclo('0','0','0', ESP, "R1 libera reset -> ESPERA");

        ir_a_aceptado;
        ciclo('1','1','1', ESP, "R2 reset desde ACEPTADO (validar=1, codigo_ok=1)");
        ciclo('0','0','1', ESP, "R2 libera reset -> ESPERA");

        ir_a_rechazado;
        ciclo('1','1','0', ESP, "R3 reset desde RECHAZADO (validar=1, codigo_ok=0)");
        ciclo('0','0','0', ESP, "R3 libera reset -> ESPERA");

        -- ---------------- Validacion de codigo correcto / incorrecto
        ir_a_espera;
        ciclo('0','1','1', ACE, "V1 codigo correcto -> ACEPTADO");
        ir_a_espera;
        ciclo('0','1','0', REC, "V2 codigo incorrecto -> RECHAZADO");

        -- ---------------- Cambios de codigo sin validar (se conserva el resultado)
        ir_a_espera;
        ciclo('0','0','1', ESP, "C1 ESPERA: codigo_ok=1 sin validar");
        ciclo('0','0','0', ESP, "C1 ESPERA: codigo_ok=0 sin validar");
        ir_a_aceptado;
        ciclo('0','0','0', ACE, "C2 ACEPTADO: codigo_ok=0 sin validar");
        ciclo('0','0','1', ACE, "C2 ACEPTADO: codigo_ok=1 sin validar");
        ciclo('0','0','0', ACE, "C2 ACEPTADO: codigo_ok=0 sin validar");
        ir_a_rechazado;
        ciclo('0','0','1', REC, "C3 RECHAZADO: codigo_ok=1 sin validar");
        ciclo('0','0','0', REC, "C3 RECHAZADO: codigo_ok=0 sin validar");
        ciclo('0','0','1', REC, "C3 RECHAZADO: codigo_ok=1 sin validar");

        -- ---------------- Nueva validacion desde cada estado
        ir_a_espera;    ciclo('0','1','1', ACE, "N1 ESPERA    + correcto   -> ACEPTADO");
        ir_a_espera;    ciclo('0','1','0', REC, "N2 ESPERA    + incorrecto -> RECHAZADO");
        ir_a_aceptado;  ciclo('0','1','1', ACE, "N3 ACEPTADO  + correcto   -> ACEPTADO");
        ir_a_aceptado;  ciclo('0','1','0', REC, "N4 ACEPTADO  + incorrecto -> RECHAZADO");
        ir_a_rechazado; ciclo('0','1','1', ACE, "N5 RECHAZADO + correcto   -> ACEPTADO");
        ir_a_rechazado; ciclo('0','1','0', REC, "N6 RECHAZADO + incorrecto -> RECHAZADO");

        -- ---------------- Validacion mantenida varios ciclos
        -- La FSM aislada reevalua en cada ciclo con validar = 1 (tabla de
        -- transiciones). En el sistema real el detector de flanco garantiza
        -- que validar dure un solo ciclo por pulsacion.
        ir_a_espera;
        ciclo('0','1','1', ACE, "M1 validar mantenido ciclo 1 (correcto)");
        ciclo('0','1','1', ACE, "M1 validar mantenido ciclo 2 (correcto)");
        ciclo('0','1','1', ACE, "M1 validar mantenido ciclo 3 (correcto)");
        ciclo('0','1','0', REC, "M1 validar mantenido, cambia codigo -> RECHAZADO");
        ciclo('0','1','0', REC, "M1 validar mantenido (incorrecto)");
        ciclo('0','0','1', REC, "M1 se suelta validar: conserva RECHAZADO");

        -- ---------------- Comprobacion incorrecta intencional (Hito 4)
        if FORZAR_ERROR then
            ciclo('0','0','0', ACE, "FORZADO: se espera ACEPTADO pero la FSM esta en RECHAZADO");
        end if;

        -- ---------------- Cierre
        if errores = 0 then
            report "FIN tb_fsm_acceso: " & integer'image(n_pruebas)
                 & " comprobaciones, 0 errores." severity note;
        else
            report "FIN tb_fsm_acceso: " & integer'image(errores) & " ERROR(ES) en "
                 & integer'image(n_pruebas) & " comprobaciones. Revisar Transcript y Wave."
                 severity error;
        end if;
        fin <= true;
        wait;
    end process;

end architecture sim;

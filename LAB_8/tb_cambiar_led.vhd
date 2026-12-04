-- ============================================================================
-- tb_cambiar_led.vhd  (HITO 1, punto 3 - verificacion del sistema completo)
-- Verifica con assert que LED0 conmuta una sola vez por pulsacion de KEY1:
-- pulsacion, pulsacion mantenida, liberacion y dos pulsaciones sucesivas.
-- KEY1 y KEY0 cambian en instantes no coincidentes con el flanco de reloj.
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity tb_cambiar_led is
end entity tb_cambiar_led;

architecture sim of tb_cambiar_led is
    constant T : time := 20 ns;

    signal CLOCK_50 : std_logic := '0';
    signal KEY      : std_logic_vector(1 downto 0) := "11";   -- sueltos
    signal LED      : std_logic_vector(7 downto 0);
    signal fin      : boolean := false;
    signal n_cambios : integer := 0;   -- cantidad de conmutaciones de LED0
begin

    -- Monitor: cuenta cada conmutacion de LED0 (detecta oscilaciones que un
    -- muestreo puntual podria no ver)
    contador : process(LED(0))
    begin
        if now > 0 ns then
            n_cambios <= n_cambios + 1;
        end if;
    end process;

    CLOCK_50 <= not CLOCK_50 after T/2 when not fin else '0';

    u_dut : entity work.cambiar_led
        port map (CLOCK_50 => CLOCK_50, KEY => KEY, LED => LED);

    estimulos : process
        variable errores : integer := 0;

        variable base : integer := 0;

        procedure cambios (n : integer; msg : string) is
        begin
            assert n_cambios = base + n
                report "ERROR: " & msg & " (conmutaciones = "
                     & integer'image(n_cambios - base) & ", esperadas " & integer'image(n) & ")"
                severity error;
            if n_cambios /= base + n then
                errores := errores + 1;
            end if;
        end procedure;

        procedure verificar (esperado : std_logic; msg : string) is
        begin
            assert LED(0) = esperado
                report "ERROR: " & msg & " (LED0 = " & std_logic'image(LED(0)) & ")"
                severity error;
            if LED(0) /= esperado then
                errores := errores + 1;
            end if;
        end procedure;
    begin
        -- Reset con KEY0
        KEY(0) <= '0'; wait for 6*T + 3 ns;
        KEY(0) <= '1'; wait for 5*T + 6 ns;
        verificar('0', "tras el reset LED0 debe estar apagado");
        base := n_cambios;

        -- 1) Una pulsacion
        KEY(1) <= '0'; wait for 6*T + 11 ns;
        verificar('1', "1: una pulsacion debe encender LED0");

        -- 2) Pulsacion mantenida (50 ciclos), muestreando varias veces
        for i in 1 to 5 loop
            wait for 10*T + 1 ns;
            verificar('1', "2: mantener presionado no debe volver a conmutar");
        end loop;

        -- 3) Liberacion
        KEY(1) <= '1'; wait for 8*T + 13 ns;
        verificar('1', "3: soltar no debe modificar LED0");
        cambios(1, "1-3: una pulsacion (mantenida y liberada) = una conmutacion");
        base := n_cambios;

        -- 4) Dos pulsaciones sucesivas
        KEY(1) <= '0'; wait for 5*T + 9 ns;
        verificar('0', "4a: primera pulsacion -> LED0 apagado");
        KEY(1) <= '1'; wait for 5*T + 4 ns;
        verificar('0', "4b: liberacion intermedia sin cambios");
        KEY(1) <= '0'; wait for 7*T + 17 ns;
        verificar('1', "4c: segunda pulsacion -> LED0 encendido");
        KEY(1) <= '1'; wait for 6*T + 2 ns;
        verificar('1', "4d: liberacion final sin cambios");
        cambios(2, "4: dos pulsaciones = dos conmutaciones");

        -- 5) Reset con LED encendido
        KEY(0) <= '0'; wait for 5*T + 7 ns;
        verificar('0', "5: el reset apaga LED0");
        KEY(0) <= '1'; wait for 4*T + 5 ns;

        assert LED(7 downto 1) = "0000000"
            report "ERROR: LED7..LED1 deben permanecer apagados" severity error;

        if errores = 0 then
            report "FIN tb_cambiar_led: todas las comprobaciones pasaron." severity note;
        else
            report "FIN tb_cambiar_led: " & integer'image(errores) & " error(es)." severity error;
        end if;
        fin <= true;
        wait;
    end process;

end architecture sim;

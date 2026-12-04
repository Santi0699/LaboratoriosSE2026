-- ============================================================================
-- tb_detector_flanco.vhd  (HITO 1, punto 3 - verificacion del pulso)
-- Cadena bajo prueba: KEY1 (activo bajo) -> NOT -> sincronizador_2ff ->
-- detector_flanco. Se comprueba con assert:
--   * una pulsacion produce exactamente 1 pulso
--   * el pulso dura exactamente 1 ciclo de reloj
--   * mantener presionado no genera pulsos adicionales
--   * soltar no genera pulso
--   * dos pulsaciones sucesivas producen 2 pulsos
--   * una pulsacion mantenida durante el reset no genera pulso al liberarlo
-- KEY1 cambia en instantes NO coincidentes con el flanco de reloj.
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity tb_detector_flanco is
end entity tb_detector_flanco;

architecture sim of tb_detector_flanco is
    constant T : time := 20 ns;                 -- CLOCK_50

    signal clk       : std_logic := '0';
    signal reset     : std_logic := '1';
    signal key1      : std_logic := '1';        -- suelto (activo bajo)
    signal key1_inv  : std_logic;
    signal key1_sync : std_logic;
    signal pulso     : std_logic;

    signal n_pulsos  : integer := 0;            -- contador de pulsos
    signal fin       : boolean := false;
begin

    clk <= not clk after T/2 when not fin else '0';

    key1_inv <= not key1;

    u_sync : entity work.sincronizador_2ff
        port map (clk => clk, entrada_async => key1_inv, salida_sync => key1_sync);

    u_dut : entity work.detector_flanco
        port map (clk => clk, reset => reset, entrada_sync => key1_sync, pulso => pulso);

    -- Monitor: cuenta pulsos y verifica que duren exactamente un ciclo
    monitor : process(clk)
        variable pulso_anterior : std_logic := '0';
    begin
        if rising_edge(clk) then
            if pulso = '1' then
                n_pulsos <= n_pulsos + 1;
                assert pulso_anterior = '0'
                    report "ERROR: el pulso dura mas de un ciclo de reloj" severity error;
            end if;
            pulso_anterior := pulso;
        end if;
    end process;

    estimulos : process
        variable base : integer;
    begin
        -- Reset inicial (cubre el arranque de los registros)
        reset <= '1';
        wait for 5*T + 3 ns;
        reset <= '0';
        wait for 4*T + 7 ns;
        assert n_pulsos = 0 report "ERROR: pulso espurio al salir del reset" severity error;

        -- 1) Una pulsacion (cambia a mitad de periodo, no en el flanco)
        base := n_pulsos;
        key1 <= '0';                      -- presionar
        wait for 6*T + 11 ns;
        assert n_pulsos = base + 1
            report "ERROR 1: una pulsacion debe generar exactamente 1 pulso" severity error;

        -- 2) Pulsacion mantenida: 40 ciclos mas presionado
        wait for 40*T + 3 ns;
        assert n_pulsos = base + 1
            report "ERROR 2: mantener presionado no debe generar nuevos pulsos" severity error;

        -- 3) Liberacion
        key1 <= '1';
        wait for 8*T + 13 ns;
        assert n_pulsos = base + 1
            report "ERROR 3: soltar el pulsador no debe generar pulso" severity error;

        -- 4) Dos pulsaciones sucesivas
        base := n_pulsos;
        key1 <= '0'; wait for 5*T + 9 ns;
        key1 <= '1'; wait for 5*T + 4 ns;
        key1 <= '0'; wait for 7*T + 17 ns;
        key1 <= '1'; wait for 6*T + 2 ns;
        assert n_pulsos = base + 2
            report "ERROR 4: dos pulsaciones deben generar exactamente 2 pulsos" severity error;

        -- 5) Pulsador presionado mientras se aplica el reset y al liberarlo
        base := n_pulsos;
        key1  <= '0'; wait for 1 ns;
        reset <= '1'; wait for 6*T + 5 ns;
        reset <= '0'; wait for 6*T + 8 ns;
        key1  <= '1'; wait for 6*T;
        assert n_pulsos = base
            report "ERROR 5: no debe haber pulso por una pulsacion cubierta por el reset" severity error;

        report "FIN tb_detector_flanco: pulsos contados = " & integer'image(n_pulsos)
             & " (esperado 3). Revisar Transcript: no debe haber mensajes de ERROR." severity note;
        fin <= true;
        wait;
    end process;

end architecture sim;

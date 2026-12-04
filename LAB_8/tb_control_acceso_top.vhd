-- ============================================================================
-- tb_control_acceso_top.vhd  (verificacion adicional del sistema integrado)
-- Simula el top-level con pulsadores activos en bajo cambiando en instantes
-- arbitrarios, igual que se probara en la placa (Hito 6).
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity tb_control_acceso_top is
end entity tb_control_acceso_top;

architecture sim of tb_control_acceso_top is
    constant T : time := 20 ns;

    signal CLOCK_50 : std_logic := '0';
    signal KEY      : std_logic_vector(1 downto 0) := "11";
    signal SW       : std_logic_vector(3 downto 0) := "0000";
    signal LED      : std_logic_vector(7 downto 0);
    signal fin      : boolean := false;

    constant ESP : std_logic_vector(2 downto 0) := "001";   -- LED2..LED0
    constant ACE : std_logic_vector(2 downto 0) := "010";
    constant REC : std_logic_vector(2 downto 0) := "100";
begin

    CLOCK_50 <= not CLOCK_50 after T/2 when not fin else '0';

    u_dut : entity work.control_acceso_top
        port map (CLOCK_50 => CLOCK_50, KEY => KEY, SW => SW, LED => LED);

    estimulos : process
        variable errores : integer := 0;

        procedure verificar (esperado : std_logic_vector(2 downto 0); msg : string) is
        begin
            assert LED(2 downto 0) = esperado
                report "ERROR [" & msg & "]" severity error;
            if LED(2 downto 0) /= esperado then errores := errores + 1; end if;
        end procedure;

        procedure pulsar_key1 (duracion : time) is
        begin
            KEY(1) <= '0'; wait for duracion;
            KEY(1) <= '1'; wait for 6*T + 3 ns;
        end procedure;

        procedure pulsar_key0 is
        begin
            KEY(0) <= '0'; wait for 5*T + 7 ns;
            KEY(0) <= '1'; wait for 4*T + 1 ns;
        end procedure;
    begin
        pulsar_key0;                       verificar(ESP, "estado tras reset");

        SW <= "1010"; wait for 3*T + 5 ns; verificar(ESP, "cambiar SW sin validar");
        pulsar_key1(8*T + 9 ns);           verificar(ACE, "codigo 1010 aceptado");

        SW <= "0000"; wait for 4*T + 2 ns; verificar(ACE, "SW cambia sin validar: se conserva");
        SW <= "1011"; pulsar_key1(200*T);  verificar(REC, "1011 rechazado (pulsacion larga)");
        SW <= "1010"; wait for 5*T + 4 ns; verificar(REC, "SW=1010 sin validar: se conserva");
        pulsar_key1(4*T + 13 ns);          verificar(ACE, "nueva validacion desde rechazado");
        SW <= "0101"; wait for 2*T + 9 ns;
        pulsar_key1(6*T + 1 ns);           verificar(REC, "0101 rechazado desde aceptado");
        SW <= "1110"; pulsar_key1(5*T);    verificar(REC, "1110 rechazado desde rechazado");
        SW <= "1010"; wait for 2*T;
        pulsar_key1(5*T + 3 ns);           verificar(ACE, "1010 aceptado");
        pulsar_key1(5*T + 11 ns);          verificar(ACE, "1010 aceptado de nuevo");

        -- Reset con prioridad: KEY1 y KEY0 presionados a la vez
        KEY(1) <= '0'; KEY(0) <= '0'; wait for 6*T + 5 ns;
        verificar(ESP, "reset con prioridad sobre validar");
        KEY(0) <= '1'; wait for 6*T + 3 ns;
        verificar(ESP, "KEY1 mantenido al liberar reset no valida");
        KEY(1) <= '1'; wait for 6*T;
        verificar(ESP, "soltar KEY1 no valida");

        assert LED(7 downto 3) = "00000" report "ERROR: LED7..LED3 deben estar apagados" severity error;

        if errores = 0 then
            report "FIN tb_control_acceso_top: todas las comprobaciones pasaron." severity note;
        else
            report "FIN tb_control_acceso_top: " & integer'image(errores) & " error(es)." severity error;
        end if;
        fin <= true;
        wait;
    end process;

end architecture sim;

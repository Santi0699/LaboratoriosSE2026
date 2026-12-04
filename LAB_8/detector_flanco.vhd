-- ============================================================================
-- detector_flanco.vhd
-- Detector de flanco ascendente para una senal YA sincronizada.
-- Genera un pulso de exactamente un ciclo de reloj por cada transicion 0->1
-- de entrada_sync. Mantener la entrada en '1' no genera nuevos pulsos.
--
--   pulso = entrada_sync AND NOT q_prev   (q_prev = entrada_sync del ciclo previo)
--
-- Reset sincrono, activo en alto:
--   * q_prev copia la entrada durante el reset: al liberarlo no se interpreta
--     como "flanco" un pulsador que ya estaba presionado.
--   * el pulso se enmascara mientras reset = '1' (sin cambios espurios).
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity detector_flanco is
    port (
        clk          : in  std_logic;   -- Reloj del sistema (CLOCK_50)
        reset        : in  std_logic;   -- Reset sincrono, activo en alto
        entrada_sync : in  std_logic;   -- Entrada sincronizada, activa en alto
        pulso        : out std_logic    -- Pulso de 1 ciclo por flanco 0->1
    );
end entity detector_flanco;

architecture rtl of detector_flanco is
    signal q_prev : std_logic := '1';   -- valor de power-up: no hay flanco al arrancar
begin

    process(clk)
    begin
        if rising_edge(clk) then
            -- Con o sin reset se memoriza el valor actual; el reset solo
            -- bloquea la salida (ver asignacion concurrente).
            q_prev <= entrada_sync;
        end if;
    end process;

    pulso <= entrada_sync and (not q_prev) and (not reset);

end architecture rtl;

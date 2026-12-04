-- ============================================================================
-- cambiar_led.vhd  (top-level del HITO 1)
-- LED0 conmuta una sola vez por cada pulsacion de KEY1.
--
--   KEY1 (activo bajo) -> inversion -> sincronizador 2FF -> detector de flanco
--                      -> registro T de LED0
--   KEY0 (activo bajo) -> inversion -> sincronizador 2FF -> reset (activo alto)
--
-- Puertos con los mismos nombres que la tabla de pines de la DE0-Nano, para
-- reutilizar las asignaciones del .qsf.
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity cambiar_led is
    port (
        CLOCK_50 : in  std_logic;
        KEY      : in  std_logic_vector(1 downto 0);  -- activos en bajo
        LED      : out std_logic_vector(7 downto 0)
    );
end entity cambiar_led;

architecture structural of cambiar_led is
    signal key1_inv   : std_logic;  -- KEY1 con polaridad activa en alto
    signal key0_inv   : std_logic;  -- KEY0 con polaridad activa en alto
    signal key1_sync  : std_logic;  -- KEY1 sincronizado
    signal reset_sync : std_logic;  -- reset sincronizado, activo en alto
    signal pulso      : std_logic;  -- 1 ciclo por pulsacion
    signal led_reg    : std_logic := '0';
begin

    key1_inv <= not KEY(1);
    key0_inv <= not KEY(0);

    u_sync_key1 : entity work.sincronizador_2ff
        port map (clk => CLOCK_50, entrada_async => key1_inv, salida_sync => key1_sync);

    u_sync_key0 : entity work.sincronizador_2ff
        port map (clk => CLOCK_50, entrada_async => key0_inv, salida_sync => reset_sync);

    u_det : entity work.detector_flanco
        port map (clk => CLOCK_50, reset => reset_sync, entrada_sync => key1_sync, pulso => pulso);

    -- Registro de LED0 (flip-flop T con reset sincrono)
    process(CLOCK_50)
    begin
        if rising_edge(CLOCK_50) then
            if reset_sync = '1' then
                led_reg <= '0';
            elsif pulso = '1' then
                led_reg <= not led_reg;
            end if;
        end if;
    end process;

    LED(0)          <= led_reg;
    LED(7 downto 1) <= (others => '0');

end architecture structural;

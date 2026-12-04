-- ============================================================================
-- control_acceso_top.vhd  (top-level del HITO 5, VHDL estructural)
--
--  KEY(1) --NOT--> [sincronizador_2ff] --key1_sync--> [detector_flanco] --validar--+
--  KEY(0) --NOT--> [sincronizador_2ff] --reset_sync------+----------------------+   |
--                                                        |                      v   v
--  SW(3..0) -----> [comparador_codigo] --codigo_ok-----------------------> [fsm_acceso]
--                                                                          |  |  |
--                                                    LED(0) <- led_espera -+  |  |
--                                                    LED(1) <- led_aceptado --+  |
--                                                    LED(2) <- led_rechazado ----+
--  CLOCK_50: reloj comun de sincronizadores, detector y FSM.
--
--  SW se usa directamente (condicion de la practica: el codigo se fija antes
--  de pulsar KEY1 y permanece estable durante la validacion).
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity control_acceso_top is
    port (
        CLOCK_50 : in  std_logic;
        KEY      : in  std_logic_vector(1 downto 0);  -- KEY0 = reset, KEY1 = validar (activos bajo)
        SW       : in  std_logic_vector(3 downto 0);  -- codigo ingresado (SW3..SW0)
        LED      : out std_logic_vector(7 downto 0)   -- LED0 espera, LED1 aceptado, LED2 rechazado
    );
end entity control_acceso_top;

architecture structural of control_acceso_top is

    component sincronizador_2ff is
        port (
            clk           : in  std_logic;
            entrada_async : in  std_logic;
            salida_sync   : out std_logic
        );
    end component;

    component detector_flanco is
        port (
            clk          : in  std_logic;
            reset        : in  std_logic;
            entrada_sync : in  std_logic;
            pulso        : out std_logic
        );
    end component;

    component comparador_codigo is
        generic (CODIGO_AUTORIZADO : std_logic_vector(3 downto 0) := "1010");
        port (
            codigo    : in  std_logic_vector(3 downto 0);
            codigo_ok : out std_logic
        );
    end component;

    component fsm_acceso is
        port (
            reset         : in  std_logic;
            clock         : in  std_logic;
            validar       : in  std_logic;
            codigo_ok     : in  std_logic;
            led_espera    : out std_logic;
            led_aceptado  : out std_logic;
            led_rechazado : out std_logic
        );
    end component;

    signal key1_inv   : std_logic;
    signal key0_inv   : std_logic;
    signal key1_sync  : std_logic;
    signal reset_sync : std_logic;
    signal validar    : std_logic;
    signal codigo_ok  : std_logic;

begin

    -- Inversion de polaridad: pulsadores activos en bajo -> activos en alto
    key1_inv <= not KEY(1);
    key0_inv <= not KEY(0);

    u_sync_validar : sincronizador_2ff
        port map (clk => CLOCK_50, entrada_async => key1_inv, salida_sync => key1_sync);

    u_sync_reset : sincronizador_2ff
        port map (clk => CLOCK_50, entrada_async => key0_inv, salida_sync => reset_sync);

    u_detector : detector_flanco
        port map (clk => CLOCK_50, reset => reset_sync, entrada_sync => key1_sync, pulso => validar);

    u_comparador : comparador_codigo
        generic map (CODIGO_AUTORIZADO => "1010")
        port map (codigo => SW, codigo_ok => codigo_ok);

    u_fsm : fsm_acceso
        port map (
            reset         => reset_sync,
            clock         => CLOCK_50,
            validar       => validar,
            codigo_ok     => codigo_ok,
            led_espera    => LED(0),
            led_aceptado  => LED(1),
            led_rechazado => LED(2)
        );

    LED(7 downto 3) <= (others => '0');

end architecture structural;

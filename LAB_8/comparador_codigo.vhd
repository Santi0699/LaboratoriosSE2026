-- ============================================================================
-- comparador_codigo.vhd
-- Logica combinacional FUERA de la FSM: compara el codigo de los SW con el
-- codigo autorizado (1010 por defecto) y entrega una entrada logica de 1 bit.
-- ============================================================================
library IEEE;
use IEEE.STD_LOGIC_1164.ALL;

entity comparador_codigo is
    generic (
        CODIGO_AUTORIZADO : std_logic_vector(3 downto 0) := "1010"  -- SW3..SW0
    );
    port (
        codigo    : in  std_logic_vector(3 downto 0);
        codigo_ok : out std_logic
    );
end entity comparador_codigo;

architecture rtl of comparador_codigo is
begin
    codigo_ok <= '1' when codigo = CODIGO_AUTORIZADO else '0';
end architecture rtl;

-- Hito 1: medio sumador (asignaciones concurrentes)
library IEEE;
use IEEE.STD_LOGIC_1164.all;

entity medio_sumador is
    port (
        A : in  std_logic;
        B : in  std_logic;
        S : out std_logic;   -- suma
        C : out std_logic    -- acarreo
    );
end entity medio_sumador;

architecture rtl of medio_sumador is
begin
    S <= A xor B;
    C <= A and B;
end architecture rtl;

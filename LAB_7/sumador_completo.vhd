-- Hito 2: sumador completo de 1 bit con dos medios sumadores
library IEEE;
use IEEE.STD_LOGIC_1164.all;

entity sumador_completo is
    port (
        A    : in  std_logic;
        B    : in  std_logic;
        Cin  : in  std_logic;
        S    : out std_logic;
        Cout : out std_logic
    );
end entity sumador_completo;

architecture estructural of sumador_completo is
    signal s1 : std_logic;  -- suma parcial (A xor B)
    signal c1 : std_logic;  -- acarreo del primer medio sumador
    signal c2 : std_logic;  -- acarreo del segundo medio sumador
begin
    MS1 : entity work.medio_sumador
        port map (A => A,  B => B,   S => s1, C => c1);

    MS2 : entity work.medio_sumador
        port map (A => s1, B => Cin, S => S,  C => c2);

    -- Los dos acarreos parciales nunca valen '1' a la vez
    Cout <= c1 or c2;
end architecture estructural;

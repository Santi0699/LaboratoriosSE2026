-- Hito 4: sumador de N bits con for generate
library IEEE;
use IEEE.STD_LOGIC_1164.all;

entity sumador_n is
    generic (
        N : positive := 4
    );
    port (
        A    : in  std_logic_vector(N-1 downto 0);
        B    : in  std_logic_vector(N-1 downto 0);
        Cin  : in  std_logic;
        S    : out std_logic_vector(N-1 downto 0);
        Cout : out std_logic
    );
end entity sumador_n;

architecture estructural of sumador_n is
    signal carry : std_logic_vector(N downto 0);  -- N+1 acarreos
begin
    carry(0) <= Cin;

    gen_etapas : for i in 0 to N-1 generate
        FA : entity work.sumador_completo
            port map (
                A    => A(i),
                B    => B(i),
                Cin  => carry(i),
                S    => S(i),
                Cout => carry(i+1)
            );
    end generate gen_etapas;

    Cout <= carry(N);
end architecture estructural;

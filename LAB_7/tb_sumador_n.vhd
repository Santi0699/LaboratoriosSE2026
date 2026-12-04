-- Testbench exhaustivo de sumador_n (y de sumador4_bdf)
-- N = 4 -> 512 casos ; N = 2 -> 32 casos
library IEEE;
use IEEE.STD_LOGIC_1164.all;
use IEEE.NUMERIC_STD.all;

entity tb_sumador_n is
end entity tb_sumador_n;

architecture sim of tb_sumador_n is
    constant N : positive := 4;   -- cambiar a 2 para la segunda prueba
    constant MAX : integer := 2**N - 1;  -- valor maximo de A y B

    signal A, B : std_logic_vector(N-1 downto 0) := (others => '0');
    signal Cin  : std_logic := '0';
    signal S    : std_logic_vector(N-1 downto 0);
    signal Cout : std_logic;
begin
    -- Dejar UNA sola instancia UUT activa --------------------------------
    -- UUT : entity work.sumador_n
    --     generic map (N => N)
    --     port map (A => A, B => B, Cin => Cin, S => S, Cout => Cout);

    -- Para verificar el diseno grafico (solo con N = 4):
    UUT : entity work.sumador4_bdf
        port map (A => A, B => B, Cin => Cin, S => S, Cout => Cout);
    -- ----------------------------------------------------------------------

    estimulos : process
        variable resultado_esperado : integer;
        variable casos   : natural := 0;
        variable errores : natural := 0;
    begin
        for a_int in 0 to MAX loop
            for b_int in 0 to MAX loop
                for cin_int in 0 to 1 loop
                    A <= std_logic_vector(to_unsigned(a_int, N));
                    B <= std_logic_vector(to_unsigned(b_int, N));
                    if cin_int = 1 then Cin <= '1'; else Cin <= '0'; end if;
                    wait for 10 ns;

                    resultado_esperado := a_int + b_int + cin_int;
                    casos := casos + 1;

                    if (Cout & S) /= std_logic_vector(to_unsigned(resultado_esperado, N+1)) then
                        errores := errores + 1;
                    end if;
                    assert (Cout & S) = std_logic_vector(to_unsigned(resultado_esperado, N+1))
                        report "Fallo: A=" & integer'image(a_int) &
                               " B=" & integer'image(b_int) &
                               " Cin=" & integer'image(cin_int) &
                               " | obtenido=" & integer'image(to_integer(unsigned(Cout & S))) &
                               " esperado=" & integer'image(resultado_esperado)
                        severity error;
                end loop;
            end loop;
        end loop;

        -- Confirmacion final, solo despues de completar todas las pruebas
        if errores = 0 then
            report "tb_sumador_n (N=" & integer'image(N) & "): " &
                   integer'image(casos) & " casos OK" severity note;
        else
            report "tb_sumador_n (N=" & integer'image(N) & "): " &
                   integer'image(errores) & " de " & integer'image(casos) &
                   " casos fallidos" severity error;
        end if;
        wait;
    end process;
end architecture sim;

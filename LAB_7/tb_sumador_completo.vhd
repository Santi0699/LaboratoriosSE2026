-- Testbench del sumador completo: 8 casos con for loop y assert
library IEEE;
use IEEE.STD_LOGIC_1164.all;
use IEEE.NUMERIC_STD.all;

entity tb_sumador_completo is
end entity tb_sumador_completo;

architecture sim of tb_sumador_completo is
    signal A, B, Cin, S, Cout : std_logic := '0';
begin
    UUT : entity work.sumador_completo
        port map (A => A, B => B, Cin => Cin, S => S, Cout => Cout);

    estimulos : process
        variable entradas : std_logic_vector(2 downto 0);
        variable esperado : std_logic_vector(1 downto 0);  -- (Cout, S)
        variable suma     : integer;
        variable errores  : natural := 0;
    begin
        for i in 0 to 7 loop
            entradas := std_logic_vector(to_unsigned(i, 3));
            A <= entradas(2); B <= entradas(1); Cin <= entradas(0);
            wait for 10 ns;

            -- Resultado esperado: cantidad de unos entre A, B y Cin (0 a 3)
            suma := 0;
            for k in 0 to 2 loop
                if entradas(k) = '1' then suma := suma + 1; end if;
            end loop;
            esperado := std_logic_vector(to_unsigned(suma, 2));

            if (Cout & S) /= esperado then errores := errores + 1; end if;
            assert S = esperado(0)
                report "Fallo en S | A=" & std_logic'image(A) & " B=" & std_logic'image(B) &
                       " Cin=" & std_logic'image(Cin) & " | obtenido=" & std_logic'image(S) &
                       " esperado=" & std_logic'image(esperado(0))
                severity error;
            assert Cout = esperado(1)
                report "Fallo en Cout | A=" & std_logic'image(A) & " B=" & std_logic'image(B) &
                       " Cin=" & std_logic'image(Cin) & " | obtenido=" & std_logic'image(Cout) &
                       " esperado=" & std_logic'image(esperado(1))
                severity error;
        end loop;

        if errores = 0 then
            report "tb_sumador_completo: 8 casos OK" severity note;
        else
            report "tb_sumador_completo: " & integer'image(errores) & " casos fallidos" severity error;
        end if;
        wait;
    end process;
end architecture sim;

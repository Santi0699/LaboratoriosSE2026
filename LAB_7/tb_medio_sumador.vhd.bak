-- Testbench del medio sumador: 4 casos con assert
library IEEE;
use IEEE.STD_LOGIC_1164.all;

entity tb_medio_sumador is
end entity tb_medio_sumador;

architecture sim of tb_medio_sumador is
    signal A, B, S, C : std_logic := '0';

    -- Tabla de verdad esperada: (A, B, S, C)
    type fila_t  is array (0 to 3) of std_logic;
    type tabla_t is array (0 to 3) of fila_t;
    constant TABLA : tabla_t := (
        -- A    B    S    C
        ('0', '0', '0', '0'),
        ('0', '1', '1', '0'),
        ('1', '0', '1', '0'),
        ('1', '1', '0', '1')   -- EXPERIMENTO: cambiar aca el C esperado a '0'
    );
begin
    UUT : entity work.medio_sumador
        port map (A => A, B => B, S => S, C => C);

    estimulos : process
        variable errores : natural := 0;
    begin
        for i in TABLA'range loop
            A <= TABLA(i)(0);
            B <= TABLA(i)(1);
            wait for 10 ns;  -- esperar la actualizacion de las salidas

            report "Caso " & integer'image(i) & ": A=" & std_logic'image(A) &
                   " B=" & std_logic'image(B) & " -> S=" & std_logic'image(S) &
                   " C=" & std_logic'image(C);

            if S /= TABLA(i)(2) then errores := errores + 1; end if;
            assert S = TABLA(i)(2)
                report "Fallo en S | A=" & std_logic'image(A) & " B=" & std_logic'image(B) &
                       " | obtenido=" & std_logic'image(S) &
                       " esperado=" & std_logic'image(TABLA(i)(2))
                severity error;

            if C /= TABLA(i)(3) then errores := errores + 1; end if;
            assert C = TABLA(i)(3)
                report "Fallo en C | A=" & std_logic'image(A) & " B=" & std_logic'image(B) &
                       " | obtenido=" & std_logic'image(C) &
                       " esperado=" & std_logic'image(TABLA(i)(3))
                severity error;
        end loop;

        if errores = 0 then
            report "tb_medio_sumador: 4 casos OK" severity note;
        else
            report "tb_medio_sumador: " & integer'image(errores) & " comprobaciones fallidas" severity error;
        end if;
        wait;  -- fin de la simulacion
    end process;
end architecture sim;

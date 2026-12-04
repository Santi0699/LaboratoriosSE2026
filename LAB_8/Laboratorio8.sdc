# Reloj de 50 MHz de la DE0-Nano
create_clock -name CLOCK_50 -period 20.000 [get_ports {CLOCK_50}]
derive_clock_uncertainty

# Entradas asincronas: KEY se sincroniza con 2 FF; SW se usa con la condicion
# de estabilidad de la practica. Salidas a LED sin requisito temporal.
set_false_path -from [get_ports {KEY[*] SW[*]}]
set_false_path -to   [get_ports {LED[*]}]

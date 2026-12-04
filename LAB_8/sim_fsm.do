# Uso: do sim_fsm.do          -> pruebas normales (deben pasar todas)
#      do sim_fsm.do error    -> agrega la comprobacion incorrecta intencional
if {[file exists work]} {vdel -lib work -all}
vlib work
vcom -93 -work work fsm_acceso.vhd tb_fsm_acceso.vhd
if {$argc > 0 && $1 == "error"} {
    vsim -t 1ps -gFORZAR_ERROR=true work.tb_fsm_acceso
} else {
    vsim -t 1ps work.tb_fsm_acceso
}
add wave -noupdate sim:/tb_fsm_acceso/clock
add wave -noupdate sim:/tb_fsm_acceso/reset
add wave -noupdate sim:/tb_fsm_acceso/validar
add wave -noupdate sim:/tb_fsm_acceso/codigo_ok
add wave -noupdate sim:/tb_fsm_acceso/u_dut/fstate
add wave -noupdate sim:/tb_fsm_acceso/led_espera
add wave -noupdate sim:/tb_fsm_acceso/led_aceptado
add wave -noupdate sim:/tb_fsm_acceso/led_rechazado
run -all
wave zoom full

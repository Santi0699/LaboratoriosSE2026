if {[file exists work]} {vdel -lib work -all}
vlib work
vcom -93 -work work sincronizador_2ff.vhd detector_flanco.vhd comparador_codigo.vhd fsm_acceso.vhd control_acceso_top.vhd tb_control_acceso_top.vhd
vsim -t 1ps work.tb_control_acceso_top
add wave -noupdate sim:/tb_control_acceso_top/CLOCK_50
add wave -noupdate sim:/tb_control_acceso_top/KEY
add wave -noupdate sim:/tb_control_acceso_top/SW
add wave -noupdate sim:/tb_control_acceso_top/u_dut/reset_sync
add wave -noupdate sim:/tb_control_acceso_top/u_dut/validar
add wave -noupdate sim:/tb_control_acceso_top/u_dut/codigo_ok
add wave -noupdate sim:/tb_control_acceso_top/u_dut/u_fsm/fstate
add wave -noupdate sim:/tb_control_acceso_top/LED(2:0)
run -all
wave zoom full

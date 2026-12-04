# ModelSim-Altera: Tools > Tcl > Execute Macro... (o "do sim_hito1.do" en Transcript)
# Uso: do sim_hito1.do            -> testbench del detector de flanco
#      do sim_hito1.do led        -> testbench de LED0 (cambiar_led)
if {[file exists work]} {vdel -lib work -all}
vlib work
vcom -93 -work work sincronizador_2ff.vhd detector_flanco.vhd cambiar_led.vhd
vcom -93 -work work tb_detector_flanco.vhd tb_cambiar_led.vhd
if {$argc > 0 && $1 == "led"} {
    vsim -t 1ps work.tb_cambiar_led
    add wave -noupdate sim:/tb_cambiar_led/CLOCK_50
    add wave -noupdate sim:/tb_cambiar_led/KEY
    add wave -noupdate sim:/tb_cambiar_led/u_dut/key1_sync
    add wave -noupdate sim:/tb_cambiar_led/u_dut/reset_sync
    add wave -noupdate sim:/tb_cambiar_led/u_dut/pulso
    add wave -noupdate sim:/tb_cambiar_led/LED(0)
    add wave -noupdate -radix decimal sim:/tb_cambiar_led/n_cambios
} else {
    vsim -t 1ps work.tb_detector_flanco
    add wave -noupdate sim:/tb_detector_flanco/clk
    add wave -noupdate sim:/tb_detector_flanco/reset
    add wave -noupdate sim:/tb_detector_flanco/key1
    add wave -noupdate sim:/tb_detector_flanco/u_sync/etapa1
    add wave -noupdate sim:/tb_detector_flanco/u_sync/etapa2
    add wave -noupdate sim:/tb_detector_flanco/u_dut/q_prev
    add wave -noupdate sim:/tb_detector_flanco/pulso
    add wave -noupdate -radix decimal sim:/tb_detector_flanco/n_pulsos
}
run -all
wave zoom full

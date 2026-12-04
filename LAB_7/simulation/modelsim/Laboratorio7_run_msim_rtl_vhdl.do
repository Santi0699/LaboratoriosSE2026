transcript on
if {[file exists rtl_work]} {
	vdel -lib rtl_work -all
}
vlib rtl_work
vmap work rtl_work

vcom -93 -work work {E:/Laboratorio7/medio_sumador.vhd}
vcom -93 -work work {E:/Laboratorio7/sumador_completo.vhd}
vcom -93 -work work {E:/Laboratorio7/sumador_n.vhd}

vcom -93 -work work {E:/Laboratorio7/sumador4_bdf.vhd}
vcom -93 -work work {E:/Laboratorio7/tb_sumador_n.vhd}

vsim -t 1ps -L altera -L lpm -L sgate -L altera_mf -L altera_lnsim -L cycloneive -L rtl_work -L work -voptargs="+acc"  tb_sumador_n

add wave *
view structure
view signals
run -all

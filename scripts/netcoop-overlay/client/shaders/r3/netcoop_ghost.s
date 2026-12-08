function normal(shader, t_base, t_second, t_detail)
	shader:begin("netcoop_ghost", "netcoop_ghost")
		:fog(false)
		:zb(true, false)
		:blend(true, blend.srcalpha, blend.invsrcalpha)
		:sorting(2, false)
end

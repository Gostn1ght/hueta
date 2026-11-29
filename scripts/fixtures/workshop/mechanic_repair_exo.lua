CanRepair = inventory_upgrades.can_repair_item
function inventory_upgrades.can_repair_item( sec, cond, mechanic )
	local kind = ini_sys:r_string_ex(sec,"kind")
    if sec == "batteries_exo" then return false
	elseif IsItem("helmet",sec) or IsItem("outfit",sec) then return false
	elseif kind == "i_arty_cont" then return false
    else return CanRepair(sec, cond, mechanic) end
end

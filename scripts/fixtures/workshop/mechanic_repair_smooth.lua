CanRepair = inventory_upgrades.can_repair_item

function inventory_upgrades.can_repair_item( sec, cond, mechanic ) --( string, float, string )
	local obj = db.actor:object(sec)
	wpn_disc_apply = obj and IsWeapon(obj) or false
	return CanRepair(sec, cond, mechanic)
end

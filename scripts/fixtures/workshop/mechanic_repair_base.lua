function can_repair_item( sec, cond, mechanic ) --( string, float, string )
	if (sec == "pri_a17_gauss_rifle") then
		return false
	end

	if IsItem("battery", sec)
	or IsItem("device", sec)
	or IsItem("part", sec)
	or IsItem("consumable",sec)
	then
		return false
	end

	local obj = db.actor:object(sec)
	if obj then
		local clsid = obj:clsid()

		if IsWeapon(nil,clsid)
		or IsOutfit(nil,clsid)
		or IsHeadgear(nil,clsid)
		then
			return true
		elseif IsArtefact(nil,clsid) then
			return false
		end
	end

	return ini_sys:r_bool_ex(sec,"use_condition")
end

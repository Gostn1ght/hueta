local custom_actor_squadsize=2
local custom_actor_squadsize_folkhero=4
local hascustomsquadsize=false
function is_room_for_one_in_actor_squad(actor, npc)
	local max_size = 0

	-- Custom Companion Squad Size by Catspaw compatibility
	if hascustomsquadsize then
		if game_achievements.has_achievement("patriarch") then
			max_size = custom_actor_squadsize_folkhero
		else
			max_size = custom_actor_squadsize
		end
	else
		max_size = axr_companions.max_actor_squad_size + (game_achievements.has_achievement("patriarch") and 2 or 0)
	end

	if axr_companions.get_companion_count() + 1 <= max_size then
		return true
	end
	return false
end


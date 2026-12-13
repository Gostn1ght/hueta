#include "pch_script.h"
#include "HairsZone.h"
#include "Actor.h"
#include "netcoop.h"
#include "level.h"
#include "PhysicsShellHolder.h"
#include "entity_alive.h"
#include "PHMovementControl.h"
#include "CharacterPhysicsSupport.h"
#include "inventory_item.h"
#include "xrMessages.h"
#include "../xrengine/xr_collide_form.h"

bool CHairsZone::BlowoutState()
{
	bool result = inherited::BlowoutState();
	if (!result) UpdateBlowout();

	return result;
}

void CHairsZone::CheckForAwaking()
{
	for (OBJECT_INFO_VEC_IT it = m_ObjectInfoMap.begin();
	     m_ObjectInfoMap.end() != it; ++it)
	{
		CObject* pObject = (*it).object;
		if (!pObject) continue;

		CEntityAlive* pEnt = smart_cast<CEntityAlive*>(pObject);
		if (pEnt)
		{
			float sp = pEnt->character_physics_support()->movement()->GetVelocityActual();
            // The server follows an owning client's accepted poses. Its
            // stationary proxy controller does not contain that player's speed.
            if (CActor* actor = smart_cast<CActor*>(pEnt))
                if (netcoop::server_player_copy(actor) && _valid(actor->netcoop_owner_velocity()))
                    sp = actor->netcoop_owner_velocity().magnitude();
			if (sp > m_min_speed_to_react)
			{
				SwitchZoneState(eZoneStateAwaking);
				return;
			}
		}
	}
}

void CHairsZone::Load(LPCSTR section)
{
	inherited::Load(section);
	m_min_speed_to_react = pSettings->r_float(section, "min_speed_to_react");
}

void CHairsZone::Affect(SZoneObjectInfo* O)
{
	CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(O->object);
	if (!pGameObject) return;

	if (O->zone_ignore) return;

	Fvector P;
	XFORM().transform_tiny(P, CFORM()->getSphere().P);

	Fvector hit_dir;
	hit_dir.set(::Random.randF(-.5f, .5f),
	            ::Random.randF(.0f, 1.f),
	            ::Random.randF(-.5f, .5f));
	hit_dir.normalize();


	Fvector position_in_bone_space;

	P.y = pGameObject->Position().y;

	float power = Power(pGameObject->Position().distance_to(P), Radius());
	float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();

	if (power > 0.01f)
	{
		position_in_bone_space.set(0.f, 0.f, 0.f);

		CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_eHitTypeBlowout);

		PlayHitParticles(pGameObject);

		// Acid anomalies dissolve dropped non-quest items and dead non-player corpses on the server.
		if (OnServer() && m_eHitTypeBlowout == ALife::eHitTypeChemicalBurn && !pGameObject->H_Parent())
		{
			if (CInventoryItem* item = smart_cast<CInventoryItem*>(pGameObject))
			{
				if (!item->IsQuestItem())
				{
					item->ChangeCondition(-_max(0.06f, 0.18f * power));
					if (item->GetCondition() <= 0.01f)
					{
						NET_Packet P_des;
						u_EventGen(P_des, GE_DESTROY, pGameObject->ID());
						u_EventSend(P_des);
					}
				}
			}
			else if (CEntityAlive* dead_ent = smart_cast<CEntityAlive*>(pGameObject))
			{
				if (!dead_ent->g_Alive() && !smart_cast<CActor*>(dead_ent) && O->dw_time_in_zone > 8000)
				{
					NET_Packet P_des;
					u_EventGen(P_des, GE_DESTROY, pGameObject->ID());
					u_EventSend(P_des);
				}
			}
		}
	}
}

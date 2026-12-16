#include "stdafx.h"

#include "gravizone.h"

#include "../xrphysics/PhysicsShell.h"
#include "entity_alive.h"
#include "phmovementcontrol.h"
#include "xrmessages.h"
#include "PhysicsShellHolder.h"
#include "Level.h"
#include "CharacterPhysicsSupport.h"
#include "Car.h"
#include "netcoop.h"
#include "Actor.h"

CBaseGraviZone::CBaseGraviZone(void)
{
	m_dwTeleTime = 0;
}

CBaseGraviZone::~CBaseGraviZone(void)
{
}

void CBaseGraviZone::Load(LPCSTR section)
{
	inherited::Load(section);

	m_fThrowInImpulse = pSettings->r_float(section, "throw_in_impulse"); //800.f;
	m_fThrowInImpulseAlive = pSettings->r_float(section, "throw_in_impulse_alive"); //800.f;
	m_fThrowInAtten = pSettings->r_float(section, "throw_in_atten");
	m_fBlowoutRadiusPercent = pSettings->r_float(section, "blowout_radius_percent"); //0.3f;

	m_fTeleHeight = pSettings->r_float(section, "tele_height"); //1.5f;
	m_dwTimeToTele = pSettings->r_u32(section, "time_to_tele"); //7000;
	m_dwTelePause = pSettings->r_u32(section, "tele_pause"); //1000

	if (pSettings->line_exist(section, "tele_particles_big"))
		m_sTeleParticlesBig = pSettings->r_string(section, "tele_particles_big");
	else
		m_sTeleParticlesBig = NULL;

	if (pSettings->line_exist(section, "tele_particles_small"))
		m_sTeleParticlesSmall = pSettings->r_string(section, "tele_particles_small");
	else
		m_sTeleParticlesSmall = NULL;
}

BOOL CBaseGraviZone::net_Spawn(CSE_Abstract* DC)
{
	return inherited::net_Spawn(DC);
}

void CBaseGraviZone::net_Destroy()
{
	Telekinesis().deactivate();
	inherited::net_Destroy();
}

void CBaseGraviZone::shedule_Update(u32 dt)
{
	inherited::shedule_Update(dt);
	Telekinesis().schedule_update();
}


bool CBaseGraviZone::BlowoutState()
{
	bool result = inherited::BlowoutState();

	UpdateBlowout();
	AffectObjects();
	// On pure clients, m_ObjectInfoMap may lag behind server-triggered blowouts;
	// pull the local player directly whenever inside the anomaly radius.
	if (netcoop::pure_client())
	{
		if (CActor* local_actor = smart_cast<CActor*>(Level().CurrentControlEntity()))
		{
			if (local_actor->g_Alive() && !local_actor->netcoop_seated())
			{
				Fvector center, pos, dir;
				ThrowInCenter(center);
				local_actor->Center(pos);
				dir.sub(center, pos);
				const float dist = dir.magnitude();
				if (dist > EPS_S && dist <= Radius())
				{
					dir.div(dist);
					AffectPullAlife(local_actor, dir, dist);
				}
			}
		}
	}

	return result;
}


bool CBaseGraviZone::IdleState()
{
	bool result = inherited::IdleState();

	m_dwTeleTime += Device.dwTimeDelta;

	if (!result)
	{
		if (m_dwTeleTime > m_dwTimeToTele)
		{
			for (OBJECT_INFO_VEC_IT it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
			{
				CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder *>((*it).object);

				if (GO && GO->PPhysicsShell() && Telekinesis().is_active_object(GO))
				{
					Telekinesis().deactivate(GO);
					StopTeleParticles(GO);
				}
			}
		}
		if (m_dwTeleTime > m_dwTimeToTele + m_dwTelePause)
		{
			m_dwTeleTime = 0;

			for (OBJECT_INFO_VEC_IT it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
			{
				CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder *>((*it).object);

				if (GO && GO->PPhysicsShell() && !Telekinesis().is_active_object(GO) &&
					!(netcoop::enabled() && smart_cast<CCar*>(GO)))
				{
					Telekinesis().activate(GO, 0.1f, m_fTeleHeight, m_dwTimeToTele);
					PlayTeleParticles(GO);
				}
			}
		}
	}
	else
		Telekinesis().deactivate();

	return result;
}

bool CBaseGraviZone::CheckAffectField(CPhysicsShellHolder* GO, float dist_to_radius)
{
	return dist_to_radius > BlowoutRadiusPercent(GO);
}

void CBaseGraviZone::Affect(SZoneObjectInfo* O)
{
	CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(O->object);
	if (!GO) return;


	//////////////////////////////////////////////////////////////////////////
	//	затягиваем объет по направлению к центру зоны

	Fvector throw_in_dir;
	Fvector zone_center;
	ThrowInCenter(zone_center);
	Fvector go_center;
	GO->Center(go_center);
	throw_in_dir.sub(zone_center, go_center);

	float dist = throw_in_dir.magnitude();
	float dist_to_radius = dist / Radius();

	if (!fis_zero(dist))
		throw_in_dir.mul(1.f / dist);
	else
		throw_in_dir.set(0.f, 1.f, 0.f);

	bool CanApplyPhisImpulse = GO->Local() == TRUE;

	if (CheckAffectField(GO, dist_to_radius) && CanApplyPhisImpulse)
	{
		AffectPull(GO, throw_in_dir, dist);
	}
	else
	{
		//////////////////////////////////////////////////////////////////////////
		// выброс аномалии

		//если время выброса еще не пришло
		if (m_dwBlowoutExplosionTime < (u32)m_iPreviousStateTime ||
			m_dwBlowoutExplosionTime >= (u32)m_iStateTime)
		{
			AffectPull(GO, throw_in_dir, BlowoutRadiusPercent(GO) * Radius());
			return;
		}
		AffectThrow(O, GO, throw_in_dir, dist);
	}
}

void CBaseGraviZone::ThrowInCenter(Fvector& C)
{
	Center(C);
}

void CBaseGraviZone::AffectPull(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist)
{
	if (netcoop::enabled() && smart_cast<CCar*>(GO))
	{
		if (CPhysicsShell* shell = GO->PPhysicsShell())
		{
			if (shell->isActive())
			{
				if (CPhysicsElement* root = shell->get_ElementByStoreOrder(0))
				{
					const float mass = shell->getMass();
					const float pull = _min(mass * 4.5f, _max(0.f, dist) * 0.6f * mass);
					if (_valid(pull) && pull > 0.f)
						root->applyImpulse(throw_in_dir, pull);
				}
			}
		}
		return;
	}
	CEntityAlive* EA = smart_cast<CEntityAlive*>(GO);
	if (EA && EA->g_Alive())
	{
		AffectPullAlife(EA, throw_in_dir, dist);
	}
	else if (GO && GO->PPhysicsShell())
	{
		AffectPullDead(GO, throw_in_dir, dist);
	}
}

void CBaseGraviZone::AffectPullAlife(CEntityAlive* EA, const Fvector& throw_in_dir, float dist)
{
	float rel_power = RelativePower(dist, Radius());
	float throw_power = m_fThrowInImpulseAlive * rel_power * rel_power * rel_power * rel_power * rel_power;
    // Multiplayer players could walk out of the extremely weak fifth-power
    // fringe. Keep the configured centre strength, with a stronger smooth field.
    if (netcoop::enabled() && smart_cast<CActor*>(EA) && EA->Local()) {
        throw_power = 3.4f * m_fThrowInImpulseAlive * _max(0.35f, rel_power);
    }

	Fvector vel;
	vel.set(throw_in_dir);
	vel.mul(throw_power);
	EA->character_physics_support()->movement()->AddControlVel(vel);
}

void CBaseGraviZone::AffectPullDead(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist)
{
	GO->PPhysicsShell()->applyImpulse(throw_in_dir, dist * m_fThrowInImpulse * GO->GetMass() / 100.f);
}

void CBaseGraviZone::AffectThrow(SZoneObjectInfo* O, CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist)
{
	Fvector position_in_bone_space;

	float power = Power(dist, Radius()); //Power(GO->Position().distance_to(zone_center));
	float impulse = m_fHitImpulseScale * power * GO->GetMass();

	if (power > 0.01f)
	{
		position_in_bone_space.set(0.f, 0.f, 0.f);
		CreateHit(GO->ID(), ID(), throw_in_dir, power, 0, position_in_bone_space, impulse, m_eHitTypeBlowout);
		PlayHitParticles(GO);
	}
}


void CBaseGraviZone::PlayTeleParticles(CGameObject* pObject)
{
	CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
	if (!PP) return;

	shared_str particle_str = NULL;

	//разные партиклы для объектов разного размера
	if (pObject->Radius() < SMALL_OBJECT_RADIUS)
	{
		if (!m_sTeleParticlesSmall) return;
		particle_str = m_sTeleParticlesSmall;
	}
	else
	{
		if (!m_sTeleParticlesBig) return;
		particle_str = m_sTeleParticlesBig;
	}

	PP->StartParticles(particle_str, Fvector().set(0, 1, 0), ID());
}

void CBaseGraviZone::StopTeleParticles(CGameObject* pObject)
{
	CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
	if (!PP) return;
	shared_str particle_str = NULL;

	//разные партиклы для объектов разного размера
	if (pObject->Radius() < SMALL_OBJECT_RADIUS)
	{
		if (!m_sTeleParticlesSmall) return;
		particle_str = m_sTeleParticlesSmall;
	}
	else
	{
		if (!m_sTeleParticlesBig) return;
		particle_str = m_sTeleParticlesBig;
	}

	//остановить партиклы
	PP->StopParticles(particle_str, BI_NONE, true);
}

void CBaseGraviZone::net_Relcase(CObject* O)
{
	inherited::net_Relcase(O);

	Telekinesis().remove_links(O);
}

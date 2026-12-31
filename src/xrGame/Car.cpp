#include "stdafx.h"
#include "ai_space.h"
#include "script_engine.h"
#include "ParticlesObject.h"
#include "car.h"
#include "netcoop_vehicle_dynamics.h"
#include "CustomZone.h"
//#if 0

#include "ParticlesObject.h"
//#include "Physics.h"

#ifdef DEBUG
#	include "../xrEngine/StatGraph.h"
#	include "PHDebug.h"
#endif // DEBUG

//#include "hit.h"
#include "PHDestroyable.h"

#include "cameralook.h"
#include "camerafirsteye.h"
#include "Actor.h"
#include "ActorEffector.h"
#include "math.h"
#include "script_entity_action.h"
#include "inventory.h"
#include "xrserver_objects_alife_items.h"
#include "../Include/xrRender/Kinematics.h"
#include "level.h"
#include "ui/UIMainIngameWnd.h"
//#include "UIGameCustom.h"
#include "CarWeapon.h"
#include "game_object_space.h"
#include "../xrEngine/gamemtllib.h"
//#include "PHActivationShape.h"
#include "CharacterPhysicsSupport.h"
#include "car_memory.h"
#include "../xrphysics/IPHWorld.h"
#include "../xrphysics/ExtendedGeom.h"
BONE_P_MAP CCar::bone_map = BONE_P_MAP();

// Some spawn records carry the editor placeholder "$editor", while the
// vehicle only has "idle". Never assert on a missing optional startup cycle.
static CBlend* car_play_cycle_safe(IKinematicsAnimated* animated, LPCSTR requested)
{
	if (!animated)
		return nullptr;
	MotionID motion;
	if (requested && *requested)
		motion = animated->ID_Cycle_Safe(requested);
	if (!motion.valid())
		motion = animated->ID_Cycle_Safe("idle");
	return motion.valid() ? animated->PlayCycle(motion, FALSE) : nullptr;
}

//extern CPHWorld*	ph_world;

#ifdef CAR_NEW
#include "script_game_object.h"
#include "script_hit.h"
#include "netcoop.h"
#endif

// Validate optional donor turrets before constructing their shooting object.
static bool car_mounted_weapon_available(IKinematics& model, CInifile& definition)
{
    if (!definition.line_exist("mounted_weapon_definition", "wpn_section")) return false;
    const LPCSTR section = definition.r_string("mounted_weapon_definition", "wpn_section");
    if (!section || !*section || !pSettings->section_exist(section) || !pSettings->line_exist(section, "ammo_class")) {
        Msg("! [diag][vehicle] mounted weapon unavailable: section=%s", section ? section : "<empty>");
        return false;
    }
    const LPCSTR ammo = pSettings->r_string(section, "ammo_class");
    if (!ammo || !*ammo || !pSettings->section_exist(ammo)) {
        Msg("! [diag][vehicle] mounted weapon unavailable: ammo=%s section=%s", ammo ? ammo : "<empty>", section);
        return false;
    }
    const LPCSTR keys[] = {"rotate_x_bone", "rotate_y_bone", "fire_bone"};
    for (const auto key : keys)
        if (!definition.line_exist("mounted_weapon_definition", key) ||
            model.LL_BoneID(definition.r_string("mounted_weapon_definition", key)) == BI_NONE) return false;
    return true;
}

CCar::CCar()
#ifdef CAR_NEW
:m_visual_camera(this)
#endif
{
	m_memory = NULL;
	m_driver_anim_type = 0;
	m_bone_steer = BI_NONE;
	active_camera = 0;
	camera[ectFirst] = xr_new<CCameraFirstEye>(this, CCameraBase::flRelativeLink | CCameraBase::flPositionRigid);
	camera[ectFirst]->tag = ectFirst;
	camera[ectFirst]->Load("car_firsteye_cam");

	camera[ectChase] = xr_new<CCameraLook>(this, CCameraBase::flRelativeLink);
	camera[ectChase]->tag = ectChase;
	camera[ectChase]->Load("car_look_cam");

	camera[ectFree] = xr_new<CCameraLook>(this);
	camera[ectFree]->tag = ectFree;
	camera[ectFree]->Load("car_free_cam");
	OnCameraChange(ectFirst);

	m_repairing = false;

	///////////////////////////////
	//////////////////////////////
	/////////////////////////////
	b_wheels_limited = false;
	b_engine_on = false;
	e_state_steer = idle;
	e_state_drive = neutral;
	m_current_gear_ratio = phInfinity;
	rsp = false;
	lsp = false;
	fwp = false;
	bkp = false;
	brp = false;
	///////////////////////////////
	//////////////////////////////
	/////////////////////////////
	m_exhaust_particles = "vehiclefx\\exhaust_1";
	m_car_sound = xr_new<SCarSound>(this);

	//Сѓ РјР°С€РёРЅС‹ СЃР»РѕС‚РѕРІ РІ РёРЅРІРµРЅС‚Р°СЂРµ РЅРµС‚
	inventory = xr_new<CInventory>();
	inventory->SetSlotsUseful(false);
	m_doors_torque_factor = 2.f;
	m_power_increment_factor = 0.5f;
	m_rpm_increment_factor = 0.5f;
	m_power_decrement_factor = 0.5f;
	m_rpm_decrement_factor = 0.5f;
	b_breaks = false;
	m_break_start = 0.f;
	m_break_time = 1.;
	m_breaks_to_back_rate = 1.f;

	b_exploded = false;
	m_car_weapon = NULL;
	m_power_neutral_factor = 0.25f;
	m_steer_angle = 0.f;
	m_speed_governed = false;
	m_target_speed = 0.f;
	m_throttle = 1.f;
#ifdef DEBUG
	InitDebug();
#endif

#ifdef CAR_NEW
	m_remote_control = false;

	m_camera_bone_def = BI_NONE;
	m_camera_bone_aim = BI_NONE;
	m_zoom_factor_def = 1.0F;
	m_zoom_factor_aim = 1.0F;
	m_zoom_status = false;
    m_viewport_near = -1.0F;

    m_scope_active = 0;

	m_on_before_hit_callback = NULL;
	m_on_before_use_callback = NULL;
	m_on_before_engine_callback = NULL;
#endif
}

CCar::~CCar(void)
{
	xr_delete(camera[0]);
	xr_delete(camera[1]);
	xr_delete(camera[2]);
	xr_delete(m_car_sound);
	ClearExhausts();
	xr_delete(inventory);
	xr_delete(m_car_weapon);
	xr_delete(m_memory);
	//	xr_delete			(l_tpEntityAction);

#ifdef CAR_NEW
    m_scopes.clear();
	xr_delete(m_car_drone);
#endif
}

void CCar::reinit()
{
	CEntity::reinit();
	CScriptEntity::reinit();
	if (m_memory)
		m_memory->reinit();
}

void CCar::reload(LPCSTR section)
{
	CEntity::reload(section);
	if (m_memory)
		m_memory->reload(section);
}

void CCar::cb_Steer(CBoneInstance* B)
{
#ifdef DEBUG
	VERIFY2(fsimilar(DET(B->mTransform),1.f,DET_CHECK_EPS), "Bones receive returns 0 matrix");
#endif
	CCar* C = static_cast<CCar*>(B->callback_param());
	Fmatrix m;


	m.rotateZ(C->m_steer_angle * 2.5f);

	B->mTransform.mulB_43(m);
#ifdef DEBUG
	if( !fsimilar(DET(B->mTransform),1.f,DET_CHECK_EPS) ){
	
		Log("RotatingZ angle=",C->m_steer_angle);	
		VERIFY2(0,"Bones callback returns BAD!!! matrix");
	}
#endif
}

void CCar::cb_Speedometer(CBoneInstance* B)
{
	CCar* C = static_cast<CCar*>(B->callback_param());
	if (!C) return;
	const float spd = _max(C->m_dashboard.speed_min, _min(C->m_dashboard.speed_max, C->m_netcoop_speed_kmh));
	const float ang = (spd - C->m_dashboard.speed_min) * C->m_dashboard.speed_factor * (PI / 180.f) + C->m_dashboard.speed_offset;
	Fmatrix m;
	m.rotateZ(-ang);
	B->mTransform.mulB_43(m);
}

void CCar::cb_Tachometer(CBoneInstance* B)
{
	CCar* C = static_cast<CCar*>(B->callback_param());
	if (!C) return;
	const float rpm = _max(0.f, C->m_current_rpm - C->m_dashboard.tacho_min);
	const float ang = rpm * C->m_dashboard.tacho_factor * (PI / 180.f);
	Fmatrix m;
	m.rotateZ(-ang);
	B->mTransform.mulB_43(m);
}

void CCar::cb_Fuel(CBoneInstance* B)
{
	CCar* C = static_cast<CCar*>(B->callback_param());
	if (!C) return;
	const float frac = _max(0.f, _min(1.f, C->m_netcoop_fuel_frac));
	const float ang = frac * C->m_dashboard.fuel_angle + C->m_dashboard.fuel_offset;
	Fmatrix m;
	m.rotateZ(-ang);
	B->mTransform.mulB_43(m);
}

void CCar::cb_Temp(CBoneInstance* B)
{
	CCar* C = static_cast<CCar*>(B->callback_param());
	if (!C) return;
	const float ang = _max(0.f, _min(1.f, C->m_netcoop_temp)) * C->m_dashboard.temp_angle;
	Fmatrix m;
	m.rotateZ(-ang);
	B->mTransform.mulB_43(m);
}

void CCar::cb_Gear(CBoneInstance* B)
{
	CCar* C = static_cast<CCar*>(B->callback_param());
	if (!C) return;
	const u16 g = C->m_netcoop_gear_idx;
	float rx = C->m_dashboard.gear_park_x;
	float rz = C->m_dashboard.gear_mid;
	if (g == 0) { rx = C->m_dashboard.gear_rev_x; rz = C->m_dashboard.gear_right; }
	else if (g >= 1)
	{
		rx = (g % 2 == 1) ? C->m_dashboard.gear_drive_x : C->m_dashboard.gear_rev_x;
		rz = (g <= 2) ? C->m_dashboard.gear_left : (g <= 4) ? C->m_dashboard.gear_mid : C->m_dashboard.gear_right;
	}
	Fmatrix m;
	m.setXYZ(rx, 0.f, rz);
	B->mTransform.mulB_43(m);
}

void CCar::netcoop_dashboard_init(IKinematics* K, CInifile* ini)
{
	m_dashboard = SDashboard();
	if (!K || !ini) return;
	auto bind_gauge = [&](LPCSTR bone_name, u16& slot, BoneCallback cb) -> bool {
		u16 id = K->LL_BoneID(bone_name);
		if (id == BI_NONE || id >= K->LL_BoneCount()) return false;
		slot = id;
		K->LL_GetBoneInstance(id).set_callback(bctCustom, cb, this);
		return true;
	};
	if (ini->section_exist("speedometer") && bind_gauge("speedometer", m_dashboard.bone_speed, cb_Speedometer))
	{
		m_dashboard.speed_min = READ_IF_EXISTS(ini, r_float, "speedometer", "speedometer_min_speed", 0.f);
		m_dashboard.speed_max = READ_IF_EXISTS(ini, r_float, "speedometer", "speedometer_max_speed", 180.f);
		m_dashboard.speed_factor = READ_IF_EXISTS(ini, r_float, "speedometer", "speedometer_factor", 1.2f);
		m_dashboard.speed_offset = READ_IF_EXISTS(ini, r_float, "speedometer", "speedometer_offset", 0.f);
		m_dashboard.has_gauges = true;
	}
	if (ini->section_exist("tachometer") && bind_gauge("tachometer", m_dashboard.bone_tacho, cb_Tachometer))
	{
		m_dashboard.tacho_min = READ_IF_EXISTS(ini, r_float, "tachometer", "tachometer_min_rpm", 0.f);
		m_dashboard.tacho_factor = READ_IF_EXISTS(ini, r_float, "tachometer", "tachometer_factor", 0.03f);
		m_dashboard.has_gauges = true;
	}
	if (ini->section_exist("fuel") && bind_gauge("fuel", m_dashboard.bone_fuel, cb_Fuel))
	{
		m_dashboard.fuel_angle = READ_IF_EXISTS(ini, r_float, "fuel", "fuel_angle", 1.5f);
		m_dashboard.fuel_offset = READ_IF_EXISTS(ini, r_float, "fuel", "fuel_offset", 0.f);
		m_dashboard.has_gauges = true;
	}
	if (ini->section_exist("temp") && bind_gauge("temp", m_dashboard.bone_temp, cb_Temp))
	{
		m_dashboard.temp_angle = READ_IF_EXISTS(ini, r_float, "temp", "temp_angle", 1.2f);
	}
	if (ini->section_exist("gear") && bind_gauge("gear", m_dashboard.bone_gear, cb_Gear))
	{
		m_dashboard.gear_park_x = READ_IF_EXISTS(ini, r_float, "gear", "gear_park_angle_x", 0.f);
		m_dashboard.gear_drive_x = READ_IF_EXISTS(ini, r_float, "gear", "gear_drive_angle_x", 0.25f);
		m_dashboard.gear_rev_x = READ_IF_EXISTS(ini, r_float, "gear", "gear_reverse_angle_x", -0.25f);
		m_dashboard.gear_left = READ_IF_EXISTS(ini, r_float, "gear", "gear_left_angle", -0.2f);
		m_dashboard.gear_mid = READ_IF_EXISTS(ini, r_float, "gear", "gear_middle_angle", 0.f);
		m_dashboard.gear_right = READ_IF_EXISTS(ini, r_float, "gear", "gear_right_angle", 0.2f);
	}
}

void CCar::netcoop_dashboard_clear(IKinematics* K)
{
	if (K)
	{
		for (u16 id : {m_dashboard.bone_speed, m_dashboard.bone_tacho, m_dashboard.bone_fuel, m_dashboard.bone_temp, m_dashboard.bone_gear})
			if (id != BI_NONE && id < K->LL_BoneCount())
				K->LL_GetBoneInstance(id).reset_callback();
	}
	m_dashboard = SDashboard();
}

// Core events
void CCar::Load(LPCSTR section)
{
	inherited::Load(section);
	//CPHSkeleton::Load(section);
	ISpatial* self = smart_cast<ISpatial*>(this);
	if (self) self->spatial.type |= STYPE_VISIBLEFORAI;

#ifdef CAR_NEW
	m_on_before_hit_callback = READ_IF_EXISTS(pSettings, r_string, section, "on_before_hit", nullptr);
	m_on_before_use_callback = READ_IF_EXISTS(pSettings, r_string, section, "on_before_use", nullptr);
	m_on_before_engine_callback = READ_IF_EXISTS(pSettings, r_string, section, "on_before_engine", nullptr);

	if (pSettings->line_exist(section, "use_action_hint"))
	{
		SetUseAction(pSettings->r_string(section, "use_action_hint"));
	}
#endif
}

BOOL CCar::net_Spawn(CSE_Abstract* DC)
{
#ifdef DEBUG
	InitDebug();
#endif

	if (!inherited::net_Spawn(DC))
		return (FALSE);

	CSE_Abstract *e = (CSE_Abstract*)(DC);
	CSE_ALifeCar *car = smart_cast<CSE_ALifeCar*>(e);

	CPHSkeleton::Spawn(e);
	
	IKinematics* K = smart_cast<IKinematics*>(Visual());
	IKinematicsAnimated	*A = smart_cast<IKinematicsAnimated*>(Visual());
	if (A) {
		// The helicopter already owns a paused rotor blend from Init(). A
		// second PlayCycle here would replace it and invalidate that pointer.
		if (!m_netcoop_heli.on && car->startup_animation.size())
			car_play_cycle_safe(A, *car->startup_animation);
		K->CalculateBones(TRUE);
	}

	setEnabled(TRUE);
	setVisible(TRUE);

	m_fSaveMaxRPM = m_max_rpm;
	SetfHealth(car->health);

	if (!g_Alive())
		b_exploded = true;
	else
	{
		b_exploded = false;
		processing_activate();
	}

	CDamagableItem::RestoreEffect();

	CInifile* pUserData = PKinematics(Visual())->LL_UserData();
	if (pUserData->section_exist("destroyed"))
		CPHDestroyable::Load(pUserData, "destroyed");
	if (pUserData->section_exist("mounted_weapon_definition") && car_mounted_weapon_available(*PKinematics(Visual()), *pUserData))
		m_car_weapon = xr_new<CCarWeapon>(this);

	if (pUserData->section_exist("visual_memory_definition"))
	{
		m_memory = xr_new<car_memory>(this);
		m_memory->reload(pUserData->r_string("visual_memory_definition", "section"));
	}
	
	renderable.visual->flags.set(IRenderVisualFlags::eIgnoreOptimization, TRUE);

	xr_vector<IRenderVisual*>* children = renderable.visual->get_children();

	if (children)
	{
		for (auto* child : *children)
		{
			child->flags.set(IRenderVisualFlags::eIgnoreOptimization, TRUE);
		}
	}

#ifdef CAR_NEW
	CInifile *ini = Visual()->dcast_PKinematics()->LL_UserData();
	const LPCSTR cfg = "car_definition";

    m_remote_control = !!READ_IF_EXISTS(ini, r_bool, cfg, "remote_control", FALSE);

    m_camera_bone_def = ini->line_exist(cfg, "camera_bone_def") ? K->LL_BoneID(ini->r_string(cfg, "camera_bone_def")) : BI_NONE;
    m_camera_bone_aim = ini->line_exist(cfg, "camera_bone_aim") ? K->LL_BoneID(ini->r_string(cfg, "camera_bone_aim")) : BI_NONE;
    m_zoom_factor_def = READ_IF_EXISTS(ini, r_float, cfg, "zoom_factor_def", 1.0F);
    m_zoom_factor_aim = READ_IF_EXISTS(ini, r_float, cfg, "zoom_factor_aim", 1.0F);
    m_viewport_near = READ_IF_EXISTS(ini, r_float, cfg, "viewport_near", -1.0F);

	if (ini->line_exist("camera", "cam_first"))
	{
		camera[ectFirst]->Load(ini->r_string("camera", "cam_first"));
	}
	if (ini->line_exist("camera", "cam_chase"))
	{
		camera[ectChase]->Load(ini->r_string("camera", "cam_chase"));
	}
	if (ini->line_exist("camera", "cam_free"))
	{
		camera[ectFree]->Load(ini->r_string("camera", "cam_free"));
	}

    m_scopes.clear();
    if (ini->section_exist("scopes"))
    {
        string64 key;
        string64 tmp;
        for (int i = 0; true; ++i)
        {
            xr_sprintf(key, "S%d", i);
            LPCSTR str = READ_IF_EXISTS(ini, r_string, "scopes", key, nullptr);
            if (str && _GetItemCount(str, ':') == 2)
            {
                m_scopes.emplace_back();
                SScope& I = m_scopes.back();
                I.camera_bone = K->LL_BoneID(_GetItem(str, 0, tmp, ':'));
                I.zoom_factor = (float)atof(_GetItem(str, 1, tmp, ':'));
                continue;
            }
            break;
        }
    }

    if (ini->section_exist("drone_definition"))
    {
        m_car_drone = xr_new<CCarDrone>(this);
    }

    m_visual_camera.net_Spawn(DC);
#endif

	return (CScriptEntity::net_Spawn(DC));
}

void CCar::ActorObstacleCallback(bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1, SGameMtl* material_2)
{
	if (!do_colide)
	{
		if (material_1 && material_1->Flags.test(SGameMtl::flActorObstacle))do_colide = true;
		if (material_2 && material_2->Flags.test(SGameMtl::flActorObstacle))do_colide = true;
	}
	if (!do_colide || !netcoop::enabled() || netcoop::pure_client()) return;
	// A controller can overlap a door/body after dismount or a network
	// correction. Do not ask ODE to resolve a deep penetration in one
	// step: the resulting separating impulse launched the articulated car.
	// Keep normal walking/standing contacts (depth <= 5 cm) solid.
	dxGeomUserData* other = retrieveGeomUserData(bo1 ? c.geom.g2 : c.geom.g1);
	if (!other || !PHIsShellHolderLive(other->ph_ref_object) || !other->ph_ref_object->IsActor()) return;
	// Remote player copies are kinematically repositioned on the server each
	// tick (SetPosition). Letting their capsule physically depenetrate the
	// dynamic car shell when jumping on a roof/hood launches the chassis and
	// stretches the Hinge2 wheel suspension apart. Clients already collide
	// locally against the fixed replica and ride via netcoop_actor_platform.
	if (CObject* obj = smart_cast<CObject*>(other->ph_ref_object))
	{
		if (netcoop::server_player_copy(obj))
		{
			do_colide = false;
			return;
		}
	}
	if (c.geom.depth <= 0.05f) return;
	c.geom.depth = _min(c.geom.depth, 0.02f);
	c.surface.mode |= dContactSoftERP | dContactSoftCFM;
	c.surface.soft_erp = _min(c.surface.soft_erp, 0.08f);
	c.surface.soft_cfm = _max(c.surface.soft_cfm, 0.002f);
	c.surface.mu = _min(c.surface.mu, 0.4f);
	c.surface.bounce = 0.f;
}

void CCar::SpawnInitPhysics(CSE_Abstract* D)
{
	Msg("[diag][vehicle] id=%u section=%s model=%s spawn phase=parse",ID(),cNameSect().c_str(),cNameVisual().c_str());FlushLog();
	CSE_PHSkeleton* so = smart_cast<CSE_PHSkeleton*>(D);
	R_ASSERT(so);
	ParseDefinitions(); //parse ini filling in m_driving_wheels,m_steering_wheels,m_breaking_wheels
	CreateSkeleton(D); //creates m_pPhysicsShell & fill in bone_map
	Msg("[diag][vehicle] id=%u section=%s spawn phase=physics wheels=%u doors=%u exhausts=%u",ID(),cNameSect().c_str(),u32(m_wheels_map.size()),u32(m_doors.size()),u32(m_exhausts.size()));FlushLog();
	IKinematics* K = smart_cast<IKinematics*>(Visual());
	K->CalculateBones_Invalidate(); //this need to call callbacks
	K->CalculateBones(TRUE);
	Init();
	Msg("[diag][vehicle] id=%u section=%s spawn phase=ready",ID(),cNameSect().c_str());FlushLog();
	//inits m_driving_wheels,m_steering_wheels,m_breaking_wheels values using recieved in ParceDefinitions & from bone_map
	if (netcoop::enabled()) PPhysicsShell()->add_ObjectContactCallback(ActorObstacleCallback);
	SetDefaultNetState(so);
	CPHUpdateObject::Activate();

	m_pPhysicsShell->applyImpulse(Fvector().set(0.f, -1.f, 0.f), 0.1f);
}

void CCar::net_Destroy()
{
#ifdef DEBUG
	DBgClearPlots();
#endif

#ifdef CAR_NEW
	StopEngine();
	if (OwnerActor())
	{
		OwnerActor()->use_HolderEx(nullptr, true);
	}
#endif

	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	if (m_bone_steer != BI_NONE)
	{
		pKinematics->LL_GetBoneInstance(m_bone_steer).reset_callback();
	}
	netcoop_dashboard_clear(pKinematics);
	for(auto& gear:m_netcoop_heli.gears) {
		if(gear.bone!=BI_NONE) pKinematics->LL_GetBoneInstance(gear.bone).reset_callback();
		gear.geom=nullptr;gear.bone=BI_NONE;
	}
    for (auto& link : m_netcoop_heli.links) {
        for (u16 id : {link.door, link.sleeve, link.piston})
            if (id!=BI_NONE && pKinematics && id<pKinematics->LL_BoneCount())
                pKinematics->LL_GetBoneInstance(id).reset_callback();
        link=NetcoopHeli::Link();
    }
	m_netcoop_heli.on = false;
	m_netcoop_heli.rotor_anim = false;
	CScriptEntity::net_Destroy();
	inherited::net_Destroy();
	CExplosive::net_Destroy();
	CHolderCustom::detach_Actor();
	ClearExhausts();
	m_wheels_map.clear();
	m_steering_wheels.clear();
	m_driving_wheels.clear();
	m_exhausts.clear();
	m_breaking_wheels.clear();
	m_doors_update.clear();
	m_doors.clear();
	m_gear_ratious.clear();
	m_car_sound->Destroy();
	CPHUpdateObject::Deactivate();
	CPHSkeleton::RespawnInit();
	m_damage_particles.Clear();
	CPHDestroyable::RespawnInit();
	CPHCollisionDamageReceiver::Clear();
	if (m_pPhysicsShell)
	{
		m_pPhysicsShell->Deactivate();
		m_pPhysicsShell->ZeroCallbacks();
		xr_delete(m_pPhysicsShell);
	}
	b_breaks = false;
}

void CCar::net_Save(NET_Packet& P)
{
	inherited::net_Save(P);
	SaveNetState(P);
}


BOOL CCar::net_SaveRelevant()
{
	return TRUE;
	//return !m_explosion_flags.test(CExplosive::flExploding)&&!CExplosive::IsExploded()&&!CPHDestroyable::Destroyed()&&!b_exploded;
}

void CCar::SaveNetState(NET_Packet& P)
{
	CPHSkeleton::SaveNetState(P);
	P.w_vec3(Position());
	Fvector Angle;
	XFORM().getXYZ(Angle);
	P.w_vec3(Angle);
	{
		xr_map<u16, SDoor>::iterator i, e;
		i = m_doors.begin();
		e = m_doors.end();
		P.w_u16(u16(m_doors.size()));
		for (; i != e; ++i)
			i->second.SaveNetState(P);
	}

	{
		xr_map<u16, SWheel>::iterator i, e;
		i = m_wheels_map.begin();
		e = m_wheels_map.end();
		P.w_u16(u16(m_wheels_map.size()));
		for (; i != e; ++i)
			i->second.SaveNetState(P);
	}
	P.w_float(GetfHealth());
}


void CCar::RestoreNetState(CSE_PHSkeleton* po)
{
	if (!po->_flags.test(CSE_PHSkeleton::flSavedData))return;
	CPHSkeleton::RestoreNetState(po);

	CSE_ALifeCar* co = smart_cast<CSE_ALifeCar*>(po);
	if (!co) return;
	// A replaced DCP model can have a different number of doors/wheels.
	// The legacy save stores indices, not bone IDs: do not apply a partial
	// list to different bones or dereference the end of the saved vector.
	if (co->door_states.size() != m_doors.size() || co->wheel_states.size() != m_wheels_map.size())
	{
		Msg("! Car [%s]: saved door/wheel layout differs from model; using default parts", cNameSect().c_str());
		SetDefaultNetState(po);
		return;
	}

	{
		xr_map<u16, SDoor>::iterator i, e;
		xr_vector<CSE_ALifeCar::SDoorState>::iterator ii = co->door_states.begin();
		i = m_doors.begin();
		e = m_doors.end();
		for (; i != e; ++i, ++ii)
		{
			i->second.RestoreNetState(*ii);
		}
	}
	{
		xr_map<u16, SWheel>::iterator i, e;
		xr_vector<CSE_ALifeCar::SWheelState>::iterator ii = co->wheel_states.begin();
		i = m_wheels_map.begin();
		e = m_wheels_map.end();
		for (; i != e; ++i, ++ii)
		{
			i->second.RestoreNetState(*ii);
		}
	}
	/*
		//as later may kill diable/enable state save it;
		bool enable = PPhysicsShell()->isEnabled();
	/////////////////////////////////////////////////////////////////////////
		Fmatrix restored_form;
		PPhysicsShell()->GetGlobalTransformDynamic(&restored_form);
	/////////////////////////////////////////////////////////////////////
		Fmatrix inv ,replace,sof;
		sof.setXYZ(co->o_Angle.x,co->o_Angle.y,co->o_Angle.z);
		sof.c.set(co->o_Position);
		inv.set(restored_form);
		inv.invert();
		replace.mul(sof,inv);
	////////////////////////////////////////////////////////////////////
		{
			
			PKinematics(Visual())->CalculateBones_Invalidate();
			PKinematics(Visual())->CalculateBones();
			PPhysicsShell()->DisableCollision();
			CPHActivationShape activation_shape;//Fvector start_box;m_PhysicMovementControl.Box().getsize(start_box);
	
			Fvector center;Center(center);
			Fvector obj_size;BoundingBox().getsize(obj_size);
			get_box(PPhysicsShell(),restored_form,obj_size,center);
			replace.transform(center);
			activation_shape.Create(center,obj_size,this);
			activation_shape.set_rotation(sof);
			activation_shape.Activate(obj_size,1,1.f,M_PI/8.f);
			Fvector dd;
			dd.sub(activation_shape.Position(),center);
			activation_shape.Destroy();
			sof.c.add(dd);
			PPhysicsShell()->EnableCollision();
		}
	////////////////////////////////////////////////////////////////////
		replace.mul(sof,inv);
		PPhysicsShell()->TransformPosition(replace);
		if(enable)PPhysicsShell()->Enable();
		else PPhysicsShell()->Disable();
		PPhysicsShell()->GetGlobalTransformDynamic(&XFORM());
		*/
}

void CCar::SetDefaultNetState(CSE_PHSkeleton* po)
{
	if (po->_flags.test(CSE_PHSkeleton::flSavedData))return;
	xr_map<u16, SDoor>::iterator i, e;
	i = m_doors.begin();
	e = m_doors.end();
	for (; i != e; ++i)
	{
		i->second.SetDefaultNetState();
	}
}

void CCar::shedule_Update(u32 dt)
{
	inherited::shedule_Update(dt);
	if (CPHDestroyable::Destroyed())CPHDestroyable::SheduleUpdate(dt);
	else CPHSkeleton::Update(dt);

	if (CDelayedActionFuse::isActive() && CDelayedActionFuse::Update(GetfHealth()))
	{
		//CarExplode();
	}
	if (b_exploded && !m_explosion_flags.test(flExploding) && !getEnabled()) //!m_bExploding
		setEnabled(TRUE);
#ifdef DEBUG
	DbgSheduleUpdate();
#endif
}

void CCar::UpdateEx(float fov)
{
#ifdef DEBUG
	DbgUbdateCl();
#endif

	//	Log("UpdateCL",Device.dwFrame);
	//XFORM().set(m_pPhysicsShell->mXFORM);
	VisualUpdate(fov);
	if (OwnerActor() && OwnerActor()->IsMyCamera())
	{
		cam_Update(Device.fTimeDelta, fov);
		OwnerActor()->Cameras().UpdateFromCamera(Camera());
#ifdef CAR_NEW
        OwnerActor()->Cameras().ApplyDevice((m_viewport_near < 0) ? VIEWPORT_NEAR : m_viewport_near);
#else
		if (eacFirstEye == active_camera->tag && !Level().Cameras().GetCamEffector(cefDemo))
			OwnerActor()->Cameras().ApplyDevice(VIEWPORT_NEAR);
#endif
	}
}

BOOL CCar::AlwaysTheCrow()
{
#ifdef CAR_NEW
    return TRUE;
#else
	return (m_car_weapon && m_car_weapon->IsActive());
#endif
}

void CCar::UpdateCL()
{
	inherited::UpdateCL();
	CExplosive::UpdateCL();

	if (m_car_weapon)
	{
		m_car_weapon->UpdateCL();
		if (m_memory)
			m_memory->set_camera(m_car_weapon->ViewCameraPos(), m_car_weapon->ViewCameraDir(),
			                     m_car_weapon->ViewCameraNorm());
	}
	ASCUpdate();
	netcoop_heli_rotors();
	if (Owner()) return;
	//	UpdateEx			(g_fov);
	VisualUpdate(90);
	if (GetScriptControl())
		ProcessScripts();
}

void CCar::VisualUpdate(float fov)
{
	if (m_pPhysicsShell)
	{
		m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
		IKinematics* K = smart_cast<IKinematics*>(Visual());
		K->CalculateBones();
	}

#ifdef CAR_NEW
    m_visual_camera.VisualUpdate(fov);
#endif

	m_car_sound->Update();

#ifdef CAR_NEW
    if (Owner() && !m_remote_control)
#endif
	if (Owner())
	{
		if (m_pPhysicsShell->isEnabled())
		{
			Owner()->XFORM().mul_43(XFORM(), m_sits_transforms[0]);
		}
		// 
		// 		if(OwnerActor() && OwnerActor()->IsMyCamera()) 
		// 		{
		// 			cam_Update(Device.fTimeDelta, fov);
		// 			OwnerActor()->Cameras().Update(Camera());
		// 			OwnerActor()->Cameras().ApplyDevice();
		// 		}
		// 
		/*
		if(CurrentGameUI())
		{
			CurrentGameUI()->UIMainIngameWnd->CarPanel().Show(true);
			CurrentGameUI()->UIMainIngameWnd->CarPanel().SetCarHealth(GetfHealth());
			CurrentGameUI()->UIMainIngameWnd->CarPanel().SetSpeed(lin_vel.magnitude()/1000.f*3600.f/100.f);
			CurrentGameUI()->UIMainIngameWnd->CarPanel().SetRPM(m_current_rpm/m_max_rpm/2.f);
		}
		*/
	}

	UpdateExhausts();
	m_lights.Update();
}

void CCar::renderable_Render()
{
	inherited::renderable_Render();
	if (m_car_weapon)
		m_car_weapon->Render_internal();
}

void CCar::net_Export(NET_Packet& P)
{
	inherited::net_Export(P);
	//	P.w_u32 (Level().timeServer());
	//	P.w_u16 (0);
}

void CCar::net_Import(NET_Packet& P)
{
	inherited::net_Import(P);
	//	u32 TimeStamp = 0;
	//	P.w_u32 (TimeStamp);
	//	u16 NumItems = 0;
	//	P.w_u32 (NumItems);
}

void CCar::OnHUDDraw(CCustomHUD* /**hud*/)
{
#ifdef DEBUG
	Fvector velocity;
	m_pPhysicsShell->get_LinearVel(velocity);
	UI().Font().pFontStat->SetColor		(0xffffffff);
	UI().Font().pFontStat->OutSet		(120,530);
	UI().Font().pFontStat->OutNext		("Position:      [%3.2f, %3.2f, %3.2f]",VPUSH(Position()));
	UI().Font().pFontStat->OutNext		("Velocity:      [%3.2f]",velocity.magnitude());


#endif
}

//void CCar::Hit(float P,Fvector &dir,CObject * who,s16 element,Fvector p_in_object_space, float impulse, ALife::EHitType hit_type)
void CCar::Hit(SHit* pHDS)
{
	SHit HDS = *pHDS;
	if(netcoop::enabled() && !netcoop::pure_client() && HDS.power>0.f) {
		IKinematics* model=smart_cast<IKinematics*>(Visual());
		if(model && HDS.boneID<model->LL_BoneCount()) {
			LPCSTR name=model->LL_GetData(HDS.boneID).name.c_str();
			const bool penetrates=!m_netcoop_heli.on || HDS.hit_type==ALife::eHitTypeExplosion ||
				(HDS.hit_type==ALife::eHitTypeFireWound && (HDS.armor_piercing>=0.6f || HDS.power>=1.2f));
			if(penetrates && model->LL_GetBoneVisible(HDS.boneID) && (strstr(name,"glass") || strstr(name,"window"))) {
				model->LL_SetBoneVisible(HDS.boneID,FALSE,FALSE);
				model->CalculateBones_Invalidate();
				Fmatrix bm;
				bm.mul_43(XFORM(), model->LL_GetTransform(HDS.boneID));
				if (!g_dedicated_server)
				{
					if (CParticlesObject* ps = CParticlesObject::Create("hit_fx\\hit_glass_01", TRUE))
					{
						ps->UpdateParent(bm, zero_vel);
						ps->Play(false);
					}
				}
				Msg("[diag][vehicle] id=%u section=%s broken window=%s",ID(),cNameSect().c_str(),name);
			}
		}
	}
	// Anomaly effects on vehicles: Electro stalls engine, Chemical corrodes tires.
	if (netcoop::enabled() && !netcoop::pure_client() && HDS.power > 0.f)
	{
		if (HDS.hit_type == ALife::eHitTypeShock && b_engine_on)
			StopEngine();
		else if (HDS.hit_type == ALife::eHitTypeChemicalBurn && !m_netcoop_heli.on)
		{
			for (auto& w : m_wheels_map)
				WheelHit(HDS.power * 25.f, w.first, HDS.hit_type);
		}
		else if (m_netcoop_heli.on && HDS.boneID != BI_NONE)
		{
			IKinematics* hm = smart_cast<IKinematics*>(Visual());
			if (hm && HDS.boneID < hm->LL_BoneCount())
			{
				LPCSTR bname = hm->LL_GetData(HDS.boneID).name.c_str();
				if (strstr(bname, "back_propeller") || strstr(bname, "tail"))
					m_netcoop_heli.tail_health = _max(0.f, m_netcoop_heli.tail_health - HDS.power * 0.45f);
			}
		}
	}
	// NPCs and mutants do not wreck the players' cars (owner 2026-10-24, spec
	// 2.2); players, anomalies, explosions without an NPC and falls still do.
	// configs: [netcoop_vehicles] npc_damage_factor (0 = none).
	if (netcoop::enabled() && !netcoop::pure_client() && HDS.who && HDS.who != this &&
		smart_cast<CEntityAlive*>(HDS.who) && !smart_cast<CActor*>(HDS.who))
		HDS.power *= READ_IF_EXISTS(pSettings, r_float, "netcoop_vehicles", "npc_damage_factor", 0.f);
	//if(CDelayedActionFuse::isActive()||Initiator()==u16(-1)&&HDS.hit_type==ALife::eHitTypeStrike)
	//{
	//	HDS.power=0.f;
	//}

	//if(HDS.who->ID()!=ID())
	//{
	//	CExplosive::SetInitiator(HDS.who->ID());
	//}
	WheelHit(HDS.damage(), HDS.bone(), HDS.hit_type);
	DoorHit(HDS.damage(), HDS.bone(), HDS.hit_type);
	float hitScale = 1.f, woundScale = 1.f;
	if (HDS.hit_type != ALife::eHitTypeStrike) CDamageManager::HitScale(HDS.bone(), hitScale, woundScale);
	float eff_imm = GetHitImmunity(HDS.hit_type);
	if (netcoop::enabled() && HDS.who && smart_cast<CCustomZone*>(HDS.who))
		eff_imm = _max(eff_imm, 0.35f);
	HDS.power *= eff_imm * hitScale;

#ifdef CAR_NEW
	if (m_on_before_hit_callback && strlen(m_on_before_hit_callback))
	{
		::luabind::functor<bool> lua_function;
		if (ai().script_engine().functor(m_on_before_hit_callback, lua_function))
		{
			CScriptHit tLuaHit(&HDS);
			if (!lua_function(lua_game_object(), &tLuaHit, HDS.boneID))
			{
				return;
			}
		}
	}
#endif

	// Logical durability for ground vehicles: bullets/crashes/anomalies disable
	// the vehicle into an unrepairable dead hulk at 0% HP instead of exploding;
	// only explosions or fire trigger catastrophic detonation.
	if (netcoop::enabled() && !netcoop::pure_client() && !m_netcoop_heli.on &&
		HDS.hit_type != ALife::eHitTypeExplosion && HDS.hit_type != ALife::eHitTypeBurn &&
		GetfHealth() - HDS.power <= 0.01f)
	{
		HDS.power = 0.f;
		SetfHealth(0.01f);
		if (!m_netcoop_totalled)
		{
			m_netcoop_totalled = true;
			StopEngine();
			m_fuel = 0.f;
			m_damage_particles.Play2(this);
			Msg("[diag][vehicle] id=%u section=%s totalled (unrepairable, non-explosive)", ID(), cNameSect().c_str());
		}
	}

	inherited::Hit(&HDS);

	::luabind::functor<void> hitFunct;
	if (ai().script_engine().functor("_G.CCar__OnHit", hitFunct))
	{
		const CGameObject* whoGO = smart_cast<const CGameObject*>(HDS.who);
		CScriptHit tLuaHit(&HDS);
		hitFunct(lua_game_object(), whoGO ? whoGO->lua_game_object() : (CScriptGameObject*)0, &tLuaHit, HDS.boneID);
	}

	if (!CDelayedActionFuse::isActive())
	{
		CDelayedActionFuse::CheckCondition(GetfHealth());
	}
	CDamagableItem::HitEffect();
	//if(Owner()&&Owner()->ID()==Level().CurrentEntity()->ID())
	//	CurrentGameUI()->UIMainIngameWnd->CarPanel().SetCarHealth(GetfHealth());
}

void CCar::ChangeCondition(float fDeltaCondition)
{
	CEntity::CalcCondition(-fDeltaCondition);
	CDamagableItem::HitEffect();
	if (Local() && !g_Alive() && !AlreadyDie())
		KillEntity(Initiator());
	//if(Owner()&&Owner()->ID()==Level().CurrentEntity()->ID())
	//	CurrentGameUI()->UIMainIngameWnd->CarPanel().SetCarHealth(GetfHealth());
}

void CCar::PHHit(SHit& H)
{
	if (!m_pPhysicsShell) return;
	if(netcoop::enabled()) {
		// Gravitational hits scale their impulse by target mass. Applying the
		// unrestricted value to a multi-body car launches it like debris.
		const bool anomaly=H.who && smart_cast<CCustomZone*>(H.who);
		float mass=m_pPhysicsShell->getMass();
		// Hits address one physical bone. A whole-car mass allowance applied
		// to a light hinged door/wheel can add hundreds of m/s to that body.
		IKinematics* model=smart_cast<IKinematics*>(Visual());
		u16 bone=H.bone();
		if(model && bone<model->LL_BoneCount())
			for(u16 depth=0;depth<model->LL_BoneCount();++depth) {
				if(CPhysicsElement* element=m_pPhysicsShell->get_Element(bone)) {mass=_min(mass,element->getMass());break;}
				const u16 parent=model->LL_GetData(bone).GetParentID();
				if(parent==bone || parent>=model->LL_BoneCount())break;
				bone=parent;
			}
		if(_valid(mass) && mass>0.f) {
			const float limit=mass*8.f;
			H.impulse=_valid(H.impulse) ? _max(0.f,_min(H.impulse,limit)):0.f;
			if(H.who && smart_cast<CActor*>(H.who) && H.hit_type==ALife::eHitTypeStrike)H.impulse=_min(H.impulse,mass*.1f);
			if(anomaly) H.impulse=_min(H.impulse, mass*3.5f);
		}
		else if(anomaly) H.impulse=0.f;
	}
	if (m_bone_steer == H.bone()) return;
	if (CPHUpdateObject::IsActive())
	{
		Fvector vimpulse;
		vimpulse.set(H.direction());
		vimpulse.mul(H.phys_impulse());
		vimpulse.y *= GravityFactorImpulse();
		float mag = vimpulse.magnitude();
		if (!fis_zero(mag))
		{
			vimpulse.mul(1.f / mag);
			m_pPhysicsShell->applyHit(H.bone_space_position(), vimpulse, mag, H.bone(), H.type());
		}
	}
	else
	{
		m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), H.phys_impulse(), H.bone(), H.type());
	}
}


void CCar::ApplyDamage(u16 level)
{
	CDamagableItem::ApplyDamage(level);
	switch (level)
	{
	case 1: m_damage_particles.Play1(this);
		break;
	case 2:
		{
			if (!CDelayedActionFuse::isActive())
			{
				CDelayedActionFuse::CheckCondition(GetfHealth());
			}
			m_damage_particles.Play2(this);
		}
		break;
	case 3: m_fuel = 0.f;
	}
}

void CCar::detach_Actor()
{
	if (!Owner()) return;
	Owner()->setVisible(1);
	CHolderCustom::detach_Actor();
	if (!netcoop::enabled()) PPhysicsShell()->remove_ObjectContactCallback(ActorObstacleCallback);
	NeutralDrive();
	Unclutch();
	ResetKeys();
	m_current_rpm = m_min_rpm;
	//	CurrentGameUI()->UIMainIngameWnd->CarPanel().Show(false);
	///Break();
	//H_SetParent(NULL);
	HandBreak();
	processing_deactivate();
#ifdef DEBUG
	DBgClearPlots();
#endif
#ifdef CAR_NEW
    if (m_car_drone)
    {
        m_car_drone->detach_Actor();
    }
    m_visual_camera.detach_Actor();
#endif
}

bool CCar::attach_Actor(CGameObject* actor)
{
	if (Owner() || CPHDestroyable::Destroyed()) return false;
	CHolderCustom::attach_Actor(actor);

	IKinematics* K = smart_cast<IKinematics*>(Visual());
	CInifile* ini = K->LL_UserData();
	int id;
	if (ini->line_exist("car_definition", "driver_place"))
		id = K->LL_BoneID(ini->r_string("car_definition", "driver_place"));
	else
	{
		Owner()->setVisible(0);
		id = K->LL_GetBoneRoot();
	}
	CBoneInstance& instance = K->LL_GetBoneInstance(u16(id));
	m_sits_transforms.push_back(instance.mTransform);

	OnCameraChange(ectFirst);
	PPhysicsShell()->Enable();
	if (!netcoop::enabled()) PPhysicsShell()->add_ObjectContactCallback(ActorObstacleCallback);
	//	VisualUpdate();
	processing_activate();
	ReleaseHandBreak();
	//	CurrentGameUI()->UIMainIngameWnd->CarPanel().Show(true);
	//	CurrentGameUI()->UIMainIngameWnd->CarPanel().SetCarHealth(fEntityHealth/100.f);
	//CurrentGameUI()->UIMainIngameWnd.ShowBattery(true);
	//CBoneData&	bone_data=K->LL_GetData(id);
	//Fmatrix driver_pos_tranform;
	//driver_pos_tranform.setHPB(bone_data.bind_hpb.x,bone_data.bind_hpb.y,bone_data.bind_hpb.z);
	//driver_pos_tranform.c.set(bone_data.bind_translate);
	//m_sits_transforms.push_back(driver_pos_tranform);
	//H_SetParent(actor);

#ifdef CAR_NEW
    if (m_car_drone)
    {
        m_car_drone->attach_Actor(actor);
    }
    m_visual_camera.attach_Actor(actor);
#endif
	return true;
}


bool CCar::is_Door(u16 id, xr_map<u16, SDoor>::iterator& i)
{
	i = m_doors.find(id);
	if (i == m_doors.end())
	{
		return false;
	}
	else
	{
		if (i->second.joint) //temp for fake doors
			return true;
		else
			return false;
	}
}

bool CCar::is_Door(u16 id)
{
	xr_map<u16, SDoor>::iterator i;
	i = m_doors.find(id);
	if (i == m_doors.end())
	{
		return false;
	}
	return true;
}

bool CCar::Enter(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos)
{
	xr_map<u16, SDoor>::iterator i, e;

	i = m_doors.begin();
	e = m_doors.end();
	Fvector enter_pos;
	enter_pos.add(pos, foot_pos);
	enter_pos.mul(0.5f);
	for (; i != e; ++i)
	{
		if (i->second.CanEnter(pos, dir, enter_pos)) return true;
	}
	return false;
}

bool CCar::Exit(const Fvector& pos, const Fvector& dir)
{
	xr_map<u16, SDoor>::iterator i, e;

	i = m_doors.begin();
	e = m_doors.end();
	for (; i != e; ++i)
	{
		if (i->second.CanExit(pos, dir))
		{
			i->second.GetExitPosition(m_exit_position);
			return true;
		}
	}
	return false;
}

void CCar::ParseDefinitions()
{
	bone_map.clear();

	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	bone_map.insert(mk_pair(pKinematics->LL_GetBoneRoot(), physicsBone()));
	CInifile* ini = pKinematics->LL_UserData();
	R_ASSERT2(ini, "Car has no description !!! See ActorEditor Object - UserData");
	CExplosive::Load(ini, "explosion");
	//CExplosive::SetInitiator(ID());
	m_camera_position = ini->r_fvector3("car_definition", "camera_pos");
	///////////////////////////car definition///////////////////////////////////////////////////
#ifdef CAR_NEW
	fill_wheel_vector(READ_IF_EXISTS(ini, r_string, "car_definition", "driving_wheels", nullptr), m_driving_wheels);
	fill_wheel_vector(READ_IF_EXISTS(ini, r_string, "car_definition", "steering_wheels", nullptr), m_steering_wheels);
	fill_wheel_vector(READ_IF_EXISTS(ini, r_string, "car_definition", "breaking_wheels", nullptr), m_breaking_wheels);
	fill_exhaust_vector(READ_IF_EXISTS(ini, r_string, "car_definition", "exhausts", nullptr), m_exhausts);
	fill_doors_map(READ_IF_EXISTS(ini, r_string, "car_definition", "doors", nullptr), m_doors);
#else
	fill_wheel_vector(ini->r_string("car_definition", "driving_wheels"), m_driving_wheels);
	fill_wheel_vector(ini->r_string("car_definition", "steering_wheels"), m_steering_wheels);
	fill_wheel_vector(ini->r_string("car_definition", "breaking_wheels"), m_breaking_wheels);
	fill_exhaust_vector(ini->r_string("car_definition", "exhausts"), m_exhausts);
	fill_doors_map(ini->r_string("car_definition", "doors"), m_doors);

#endif
	///////////////////////////car properties///////////////////////////////


	m_max_power = ini->r_float("car_definition", "engine_power");
	m_max_power *= (0.8f * 1000.f);
	// Cars sped up far too fast in multiplayer (owner 2026-10-24, spec 3.1):
	// [netcoop_vehicles] power_factor, or the car's own netcoop_power_factor.
	if (netcoop::enabled())
		m_max_power *= READ_IF_EXISTS(pSettings, r_float, cNameSect(), "netcoop_power_factor",
			READ_IF_EXISTS(pSettings, r_float, "netcoop_vehicles", "power_factor", 1.f));

	m_max_rpm = ini->r_float("car_definition", "max_engine_rpm");
	m_max_rpm *= (1.f / 60.f * 2.f * M_PI);


	m_min_rpm = ini->r_float("car_definition", "idling_engine_rpm");
	m_min_rpm *= (1.f / 60.f * 2.f * M_PI);

	m_power_rpm = ini->r_float("car_definition", "max_power_rpm");
	m_power_rpm *= (1.f / 60.f * 2.f * M_PI); //

	m_torque_rpm = ini->r_float("car_definition", "max_torque_rpm");
	m_torque_rpm *= (1.f / 60.f * 2.f * M_PI); //

	m_power_increment_factor = READ_IF_EXISTS(ini, r_float, "car_definition", "power_increment_factor",
	                                          m_power_increment_factor);
	m_rpm_increment_factor = READ_IF_EXISTS(ini, r_float, "car_definition", "rpm_increment_factor",
	                                        m_rpm_increment_factor);
	m_power_decrement_factor = READ_IF_EXISTS(ini, r_float, "car_definition", "power_decrement_factor",
	                                          m_power_increment_factor);
	m_rpm_decrement_factor = READ_IF_EXISTS(ini, r_float, "car_definition", "rpm_decrement_factor",
	                                        m_rpm_increment_factor);
	m_power_neutral_factor = READ_IF_EXISTS(ini, r_float, "car_definition", "power_neutral_factor",
	                                        m_power_neutral_factor);
	R_ASSERT2(m_power_neutral_factor>0.1f&&m_power_neutral_factor<1.f, "power_neutral_factor must be 0 - 1 !!");
	if (ini->line_exist("car_definition", "exhaust_particles"))
	{
		m_exhaust_particles = ini->r_string("car_definition", "exhaust_particles");
	}

	b_auto_switch_transmission = !!ini->r_bool("car_definition", "auto_transmission");

	InitParabola();

	m_axle_friction = ini->r_float("car_definition", "axle_friction");
	m_steering_speed = ini->r_float("car_definition", "steering_speed");

	if (ini->line_exist("car_definition", "break_time"))
	{
		m_break_time = ini->r_float("car_definition", "break_time");
	}
	/////////////////////////transmission////////////////////////////////////////////////////////////////////////
	float main_gear_ratio = ini->r_float("car_definition", "main_gear_ratio");

	R_ASSERT2(ini->section_exist("transmission_gear_ratio"), "no section transmission_gear_ratio");
	m_gear_ratious.push_back(ini->r_fvector3("transmission_gear_ratio", "R"));
	m_gear_ratious[0][0] = -m_gear_ratious[0][0] * main_gear_ratio;
	string32 rat_num;
	for (int i = 1; true; ++i)
	{
		xr_sprintf(rat_num, "N%d", i);
		if (!ini->line_exist("transmission_gear_ratio", rat_num)) break;
		Fvector gear_rat = ini->r_fvector3("transmission_gear_ratio", rat_num);
		gear_rat[0] *= main_gear_ratio;
		gear_rat[1] *= (1.f / 60.f * 2.f * M_PI);
		gear_rat[2] *= (1.f / 60.f * 2.f * M_PI);
		m_gear_ratious.push_back(gear_rat);
	}

	///////////////////////////////sound///////////////////////////////////////////////////////
	m_car_sound->Init();
	///////////////////////////////fuel///////////////////////////////////////////////////
	m_fuel_tank = ini->r_float("car_definition", "fuel_tank");
	m_fuel = m_fuel_tank;
	m_fuel_consumption = ini->r_float("car_definition", "fuel_consumption");
	m_fuel_consumption /= 100000.f;
	if (ini->line_exist("car_definition", "exhaust_particles"))
		m_exhaust_particles = ini->r_string("car_definition", "exhaust_particles");
	///////////////////////////////lights///////////////////////////////////////////////////
	m_lights.Init(this);
	m_lights.ParseDefinitions();


	if (ini->section_exist("animations"))
	{
		m_driver_anim_type = ini->r_u16("animations", "driver_animation_type");
	}


	if (ini->section_exist("doors"))
	{
		m_doors_torque_factor = ini->r_u16("doors", "open_torque_factor");
	}

	m_damage_particles.Init(this);
}

void CCar::CreateSkeleton(CSE_Abstract* po)
{
	if (!Visual()) return;
	IRenderVisual* pVis = Visual();
	IKinematics* pK = smart_cast<IKinematics*>(pVis);
	IKinematicsAnimated* pKA = smart_cast<IKinematicsAnimated*>(pVis);
	if (pKA)
	{
		car_play_cycle_safe(pKA, "idle");
		pK->CalculateBones(TRUE);
	}
	phys_shell_verify_object_model(*this);
	//Alundaio: p_build_shell
	/*
	#pragma todo(" replace below by P_build_Shell or call inherited")
	m_pPhysicsShell		= P_create_Shell();
	m_pPhysicsShell->build_FromKinematics(pK,&bone_map);
	m_pPhysicsShell->set_PhysicsRefObject(this);
	m_pPhysicsShell->mXFORM.set(XFORM());
	m_pPhysicsShell->Activate(true);
	m_pPhysicsShell->SetAirResistance(0.f,0.f);
	*/
	if (READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "netcoop_heli", false))
	{
		m_pPhysicsShell = P_create_Shell();
		m_pPhysicsShell->build_FromKinematics(pK, &bone_map);
		netcoop_heli_apply_com();
		m_pPhysicsShell->set_PhysicsRefObject(this);
		m_pPhysicsShell->mXFORM.set(XFORM());
		m_pPhysicsShell->Activate(false);
		m_pPhysicsShell->SetAirResistance();
	}
	else
	{
		m_pPhysicsShell = P_build_Shell(this, false, &bone_map);
	}
	//-Alundaio
	m_pPhysicsShell->SetPrefereExactIntegration();

	ApplySpawnIniToPhysicShell(&po->spawn_ini(), m_pPhysicsShell, false);
	ApplySpawnIniToPhysicShell(pK->LL_UserData(), m_pPhysicsShell, false);
}

void CCar::Init()
{
	CPHCollisionDamageReceiver::Init();

	//get reference wheel radius
	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	CInifile* ini = pKinematics->LL_UserData();
	R_ASSERT2(ini, "Car has no description !!! See ActorEditor Object - UserData");
	///SWheel& ref_wheel=m_wheels_map.find(pKinematics->LL_BoneID(ini->r_string("car_definition","reference_wheel")))->second;

	if (ini->section_exist("air_resistance"))
	{
		PPhysicsShell()->SetAirResistance(default_k_l * ini->r_float("air_resistance", "linear_factor"),
		                                  default_k_w * ini->r_float("air_resistance", "angular_factor"));
	}
	if (ini->line_exist("car_definition", "steer"))
	{
		m_bone_steer = pKinematics->LL_BoneID(ini->r_string("car_definition", "steer"));
		VERIFY2(fsimilar(DET(pKinematics->LL_GetTransform(m_bone_steer)),1.f,EPS_L), "BBADD MTX");
		pKinematics->LL_GetBoneInstance(m_bone_steer).set_callback(bctPhysics, cb_Steer, this);
	}
	netcoop_dashboard_init(pKinematics, ini);
	m_netcoop_totalled = false;
	m_steer_angle = 0.f;
	//ref_wheel.Init();
	m_ref_radius = ini->r_float("car_definition", "reference_radius"); //ref_wheel.radius;
	b_exploded = false;
	b_engine_on = false;
	b_clutch = false;
	b_starting = false;
	b_stalling = false;
	b_transmission_switching = false;
	m_root_transform.set(bone_map.find(pKinematics->LL_GetBoneRoot())->second.element->mXFORM);
	netcoop_heli_load();
	m_current_transmission_num = 0;
	m_pPhysicsShell->set_DynamicScales(1.f, 1.f);
	CDamagableItem::Init(GetfHealth(), 3);
	float l_time_to_explosion = READ_IF_EXISTS(ini, r_float, "car_definition", "time_to_explosion", 120.f);
	CDelayedActionFuse::Initialize(l_time_to_explosion, CDamagableItem::DamageLevelToHealth(2));
	{
		xr_map<u16, SWheel>::iterator i, e;
		i = m_wheels_map.begin();
		e = m_wheels_map.end();
		for (; i != e; ++i)
		{
			i->second.Init();
			i->second.CDamagableHealthItem::Init(100.f, 2);
		}
	}

	{
		xr_vector<SWheelDrive>::iterator i, e;
		i = m_driving_wheels.begin();
		e = m_driving_wheels.end();
		for (; i != e; ++i)
			i->Init();
	}

	{
		xr_vector<SWheelBreak>::iterator i, e;
		i = m_breaking_wheels.begin();
		e = m_breaking_wheels.end();
		for (; i != e; ++i)
			i->Init();
	}

	{
		xr_vector<SWheelSteer>::iterator i, e;
		i = m_steering_wheels.begin();
		e = m_steering_wheels.end();
		for (; i != e; ++i)
			i->Init();
	}

	{
		xr_vector<SExhaust>::iterator i, e;
		i = m_exhausts.begin();
		e = m_exhausts.end();
		for (; i != e; ++i)
			i->Init();
	}

	{
		xr_map<u16, SDoor>::iterator i, e;
		i = m_doors.begin();
		e = m_doors.end();
		for (; i != e; ++i)
		{
			i->second.Init();
			i->second.CDamagableHealthItem::Init(100, 1);
		}
	}

	if (ini->section_exist("damage_items"))
	{
		CInifile::Sect& data = ini->r_section("damage_items");
		for (CInifile::SectCIt I = data.Data.begin(); I != data.Data.end(); I++)
		{
			const CInifile::Item& item = *I;
			u16 index = pKinematics->LL_BoneID(*item.first);
			if (index == BI_NONE)
			{
				Msg("! [diag][vehicle] section=%s damage bone=%s absent; ignored optional damage definition", cNameSect().c_str(), *item.first);
				continue;
			}
			const float configured_health=float(atof(*item.second));
			const float health=_valid(configured_health) && configured_health>0.f ? configured_health:100.f;
			xr_map<u16, SWheel>::iterator i = m_wheels_map.find(index);

			if (i != m_wheels_map.end())
				i->second.CDamagableHealthItem::Init(health, 2);
			else
			{
				xr_map<u16, SDoor>::iterator door = m_doors.find(index);
				if (door == m_doors.end())
				{
					Msg("! [diag][vehicle] section=%s bone=%s has no physical wheel/door; ignored optional damage definition", cNameSect().c_str(), *item.first);
					continue;
				}
				door->second.CDamagableHealthItem::Init(health, 1);
			}
		}
	}


	if (ini->section_exist("immunities"))
	{
		LoadImmunities("immunities", ini);
	}

	CDamageManager::reload("car_definition", "damage", ini);

	// Donor models start parked in single-player. Multiplayer keeps the
	// physical brakes consistent with the driver's explicit parking latch.
	if (!netcoop_manual_controls() || netcoop_parking_brake()) HandBreak();
	else ReleaseHandBreak();
	Transmission(1);
}

void CCar::Revert()
{
	m_pPhysicsShell->applyForce(0, 1.5f * EffectiveGravity() * m_pPhysicsShell->getMass(), 0);
}

void CCar::NeutralDrive()
{
	xr_vector<SWheelDrive>::iterator i, e;
	i = m_driving_wheels.begin();
	e = m_driving_wheels.end();
	for (; i != e; ++i)
		i->Neutral();
	e_state_drive = neutral;
}

void CCar::ReleaseHandBreak()
{
	xr_vector<SWheelBreak>::iterator i, e;
	i = m_breaking_wheels.begin();
	e = m_breaking_wheels.end();
	for (; i != e; ++i)
		i->Neutral();
	if (e_state_drive == drive)
		Drive();
}

void CCar::Drive()
{
	if (!b_clutch || !b_engine_on) return;
	m_pPhysicsShell->Enable();
	m_current_rpm = EngineDriveSpeed();
	m_current_engine_power = EnginePower();
	xr_vector<SWheelDrive>::iterator i, e;
	i = m_driving_wheels.begin();
	e = m_driving_wheels.end();
	for (; i != e; ++i)
		i->Drive();
	e_state_drive = drive;
}

void CCar::StartEngine()
{
	if (m_netcoop_totalled || m_fuel < EPS || b_engine_on) return;
	PlayExhausts();
	m_car_sound->Start();
	b_engine_on = true;
	m_current_rpm = 0.f;
	m_netcoop_low_rpm_seconds = 0.f;
	Starter(); // ignition gets its own start grace, not a previous pedal's clock
}

void CCar::StopEngine()
{
	if (!b_engine_on) return;
	//m_car_sound->Stop();
	//StopExhausts();
	AscCall(ascSndStall);
	AscCall(ascExhoustStop);
	NeutralDrive(); //set zero speed
	b_engine_on = false;
	UpdatePower(); //set engine friction;
	m_current_rpm = 0.f;
}

void CCar::Stall()
{
	//m_car_sound->Stall();
	//StopExhausts();
	AscCall(ascSndStall);
	AscCall(ascExhoustStop);
	NeutralDrive(); //set zero speed
	b_engine_on = false;
	UpdatePower(); //set engine friction;
	m_current_rpm = 0.f;
}

void CCar::ReleasePedals()
{
	Clutch();
	NeutralDrive(); //set zero speed
	UpdatePower(); //set engine friction;
}

void CCar::SwitchEngine()
{
	if (b_engine_on) StopEngine();
	else StartEngine();
}

void CCar::Clutch()
{
	b_clutch = true;
}

void CCar::Unclutch()
{
	b_clutch = false;
}

void CCar::Starter()
{
	b_starting = true;
	m_dwStartTime = Device.dwTimeGlobal;
}

void CCar::UpdatePower()
{
	m_current_rpm = EngineDriveSpeed();
	m_current_engine_power = EnginePower();
	if (b_auto_switch_transmission && !netcoop_manual_controls() && !b_transmission_switching)
	{
		VERIFY2(CurrentTransmission()<m_gear_ratious.size(), "wrong transmission");
		if (m_current_rpm < m_gear_ratious[CurrentTransmission()][1]) TransmissionDown();
		if (m_current_rpm > m_gear_ratious[CurrentTransmission()][2]) TransmissionUp();
	}

	xr_vector<SWheelDrive>::iterator i, e;
	i = m_driving_wheels.begin();
	e = m_driving_wheels.end();
	for (; i != e; ++i)
		i->UpdatePower();
}

void CCar::SteerRight()
{
	b_wheels_limited = true; //no need to limit wheels when stiring
	m_pPhysicsShell->Enable();
	xr_vector<SWheelSteer>::iterator i, e;
	i = m_steering_wheels.begin();
	e = m_steering_wheels.end();
	for (; i != e; ++i)
		i->SteerRight();
	e_state_steer = right;
}

void CCar::SteerLeft()
{
	b_wheels_limited = true; //no need to limit wheels when stiring
	m_pPhysicsShell->Enable();
	xr_vector<SWheelSteer>::iterator i, e;
	i = m_steering_wheels.begin();
	e = m_steering_wheels.end();
	for (; i != e; ++i)
		i->SteerLeft();
	e_state_steer = left;
}

void CCar::SteerIdle()
{
	b_wheels_limited = false;
	m_pPhysicsShell->Enable();
	xr_vector<SWheelSteer>::iterator i, e;
	i = m_steering_wheels.begin();
	e = m_steering_wheels.end();
	for (; i != e; ++i)
		i->SteerIdle();
	e_state_steer = idle;
}

void CCar::SetSteer(float k)
{
	if (k < -1.f) k = -1.f;
	else if (k > 1.f) k = 1.f;
	if (_abs(k) < 0.01f)
	{
		SteerIdle();
		return;
	}
	b_wheels_limited = true;
	m_pPhysicsShell->Enable();
	xr_vector<SWheelSteer>::iterator i, e;
	i = m_steering_wheels.begin();
	e = m_steering_wheels.end();
	for (; i != e; ++i)
		i->SteerTo(k);
	e_state_steer = (k > 0.f) ? right : left;
}

void CCar::LimitWheels()
{
	if (b_wheels_limited) return;
	b_wheels_limited = true;
	xr_vector<SWheelSteer>::iterator i, e;
	i = m_steering_wheels.begin();
	e = m_steering_wheels.end();
	for (; i != e; ++i)
		i->Limit();
}

void CCar::HandBreak()
{
	xr_vector<SWheelBreak>::iterator i, e;
	i = m_breaking_wheels.begin();
	e = m_breaking_wheels.end();
	for (; i != e; ++i)
		i->HandBreak();
}

void CCar::StartBreaking()
{
	if (!b_breaks)
	{
		b_breaks = true;
		m_break_start = Device.fTimeGlobal;
	}
}

void CCar::StopBreaking()
{
	xr_vector<SWheelBreak>::iterator i, e;
	i = m_breaking_wheels.begin();
	e = m_breaking_wheels.end();
	for (; i != e; ++i)
		i->Neutral();
	if (e_state_drive == drive)
		Drive();
	b_breaks = false;
}

void CCar::PressRight()
{
	if (lsp)
	{
		if (!fwp)SteerIdle();
	}
	else
		SteerRight();
	rsp = true;
}

void CCar::PressLeft()
{
	if (rsp)
	{
		if (!fwp)SteerIdle();
	}
	else
		SteerLeft();
	lsp = true;
}

void CCar::PressForward()
{
	if (netcoop_manual_controls())
	{
        fwp = true;
        if (bkp || CurrentTransmission() == 0)
        {
            Unclutch(); NeutralDrive(); StartBreaking();
        }
        else if (b_engine_on && !brp && !m_netcoop_parking) { Clutch(); Drive(); }
		return;
	}
	if (bkp)
	{
		Unclutch();
		NeutralDrive();
	}
	else
	{
		DriveForward();
	}
	fwp = true;
}

void CCar::PressBack()
{
	if (netcoop_manual_controls())
	{
		bkp = true;
		Unclutch(); NeutralDrive(); StartBreaking();
		return;
	}
	if (fwp)
	{
		Unclutch();
		NeutralDrive();
	}
	else
	{
		//DriveBack();
		Unclutch();
		NeutralDrive();
		StartBreaking();
	}
	bkp = true;
}

void CCar::PressBreaks()
{
	if (netcoop_manual_controls()) { Unclutch(); NeutralDrive(); }
	HandBreak();
	brp = true;
}

void CCar::DriveBack()
{
	Clutch();
	Transmission(0);
	if (1 == CurrentTransmission() || 0 == CurrentTransmission())Starter();
	Drive();
}

void CCar::DriveForward()
{
	Clutch();
	if (0 == CurrentTransmission()) Transmission(1);
	if (1 == CurrentTransmission() || 0 == CurrentTransmission())Starter();
	Drive();
}

void CCar::ReleaseRight()
{
	if (lsp)
		SteerLeft();
	else
		SteerIdle();
	rsp = false;
}

void CCar::ReleaseLeft()
{
	if (rsp)
		SteerRight();
	else
		SteerIdle();
	lsp = false;
}

void CCar::ReleaseForward()
{
	if (netcoop_manual_controls())
	{
		fwp = false;
		Unclutch(); NeutralDrive();
		return;
	}
	if (bkp)
	{
		Clutch();
		Transmission(0);
		if (1 == CurrentTransmission() || 0 == CurrentTransmission())Starter();
		Drive();
	}
	else
	{
		Unclutch();
		NeutralDrive();
	}

	fwp = false;
}

void CCar::ReleaseBack()
{
	if (netcoop_manual_controls())
	{
		bkp = false;
		StopBreaking();
        Unclutch();
        NeutralDrive();
        if (fwp && b_engine_on && !brp && !m_netcoop_parking)
        {
            if (CurrentTransmission() == 0) { Unclutch(); NeutralDrive(); StartBreaking(); }
            else { Clutch(); Drive(); }
        }
		return;
	}
	if (b_breaks)
	{
		StopBreaking();
	}
	if (fwp)
	{
		Clutch();
		if (0 == CurrentTransmission()) Transmission(1);
		if (1 == CurrentTransmission() || 0 == CurrentTransmission()) Starter();
		Drive();
	}
	else
	{
		Unclutch();
		NeutralDrive();
	}
	bkp = false;
}


void CCar::ReleaseBreaks()
{
	if (netcoop_manual_controls())
	{
		brp = false;
		if (!m_netcoop_parking) ReleaseHandBreak();
		if (fwp && b_engine_on && !bkp && !m_netcoop_parking) { Clutch(); Drive(); }
		return;
	}
	ReleaseHandBreak();
	brp = false;
}

void CCar::Transmission(size_t num)
{
	if (num < m_gear_ratious.size())
	{
		if (CurrentTransmission() != num)
		{
			//m_car_sound					->TransmissionSwitch()		;
			AscCall(ascSndTransmission);
			m_current_transmission_num = num;
			m_current_gear_ratio = m_gear_ratious[num][0];
			b_transmission_switching = true;
			Drive();
		}
	}
#ifdef DEBUG
	//Log("Transmission switch %d",(u32)num);
#endif
}

void CCar::CircleSwitchTransmission()
{
	if (0 == CurrentTransmission())return;
	size_t transmission = 1 + CurrentTransmission();
	transmission = transmission % m_gear_ratious.size();
	0 == transmission ? transmission++ : transmission;
	Transmission(transmission);
}

void CCar::TransmissionUp()
{
	if (0 == CurrentTransmission())return;
	size_t transmission = 1 + CurrentTransmission();
	size_t max_transmition_num = m_gear_ratious.size() - 1;
	transmission > max_transmition_num ? transmission = max_transmition_num : transmission;
	Transmission(transmission);
}

void CCar::TransmissionDown()
{
	if (0 == CurrentTransmission())return;
	size_t transmission = CurrentTransmission() - 1;
	transmission < 1 ? transmission = 1 : transmission;
	Transmission(transmission);
}


void CCar::PhTune(float step)
{
	// The rotor already balances the world's full gravity in its flight
	// controller. The legacy car's half-gravity compensation adds free lift.
	if (m_netcoop_heli.on || netcoop::enabled())
		return;
#ifdef CAR_NEW
    if (m_car_drone)
    {
        return;
    }
#endif

	for (u16 i = PPhysicsShell()->get_ElementsNumber(); i != 0; i--)
	{
		CPhysicsElement* e = PPhysicsShell()->get_ElementByStoreOrder(i - 1);
		if (e->isActive() && e->isEnabled())
			e->applyForce(0, e->getMass() * AntiGravityAccel(), 0);
		//dBodyAddForce(e->get_body(),0,e->getMass()*AntiGravityAccel(),0);
	}
}

float CCar::EffectiveGravity()
{
	if (m_netcoop_heli.on || netcoop::enabled())
		return physics_world()->Gravity();
#ifdef CAR_NEW
    if (m_car_drone)
    {
        return physics_world()->Gravity();
    }
#endif

	float g = physics_world()->Gravity();
	if (CPHUpdateObject::IsActive())g *= 0.5f;
	return g;
}

float CCar::AntiGravityAccel()
{
	return physics_world()->Gravity() - EffectiveGravity();
}

float CCar::GravityFactorImpulse()
{
	return _sqrt(EffectiveGravity() / physics_world()->Gravity());
}

void CCar::UpdateBack()
{
    if (netcoop_manual_controls() && b_engine_on && !brp && !m_netcoop_parking &&
        PPhysicsShell() && m_gear_ratious.size() >= 2 && (fwp != bkp))
    {
        Fvector velocity;
        PPhysicsShell()->get_LinearVel(velocity);
        if (_valid(velocity))
        {
            const bool reverse = CurrentTransmission() == 0;
            const bool wants_reverse = bkp;
            if (reverse == wants_reverse || velocity.square_magnitude() <= .25f)
            {
                // S brakes until a safe stop, then drives in R. W returns
                // to first gear at a safe stop; higher forward gears remain
                // manual. Neither pedal starts the engine.
                if (reverse != wants_reverse)
                {
                    Unclutch(); NeutralDrive();
                    Transmission(wants_reverse ? 0 : 1);
                }
                StopBreaking(); Clutch(); Drive();
            }
            else
            {
                Unclutch(); NeutralDrive();
                if (!b_breaks) StartBreaking();
            }
        }
        else
        {
            Unclutch(); NeutralDrive();
            if (!b_breaks) StartBreaking();
        }
    }
	if (b_breaks)
	{
		float k = 1.f;
		float time = (Device.fTimeGlobal - m_break_start);
		if (netcoop::enabled())
		{
			const float ramp = (m_break_time * 0.4f > 0.25f) ? (m_break_time * 0.4f) : 0.25f;
			float t_norm = (time > 0.f) ? (time / ramp) : 0.f;
			if (t_norm > 1.f) t_norm = 1.f;
			k *= (0.35f + 0.65f * t_norm);
		}
		else if (time < m_break_time)
		{
			k *= (time / m_break_time);
		}
		xr_vector<SWheelBreak>::iterator i, e;
		i = m_breaking_wheels.begin();
		e = m_breaking_wheels.end();
		for (; i != e; ++i)
			i->Break(k);
		Fvector v;
		m_pPhysicsShell->get_LinearVel(v);
		//if(DriveWheelsMeanAngleRate()<m_breaks_to_back_rate)
		if (!netcoop_manual_controls() && v.dotproduct(XFORM().k) < EPS)
		{
			StopBreaking();
			DriveBack();
		}
	}
	//else
	//{
	//	UpdatePower();
	//	if(b_engine_on&&!b_starting && m_current_rpm<m_min_rpm)Stall();
	//}
}

void CCar::PlayExhausts()
{
	xr_vector<SExhaust>::iterator i, e;
	i = m_exhausts.begin();
	e = m_exhausts.end();
	for (; i != e; ++i)
		i->Play();
}

void CCar::StopExhausts()
{
	xr_vector<SExhaust>::iterator i, e;
	i = m_exhausts.begin();
	e = m_exhausts.end();
	for (; i != e; ++i)
		i->Stop();
}

void CCar::UpdateExhausts()
{
	if (!b_engine_on) return;
	xr_vector<SExhaust>::iterator i, e;
	i = m_exhausts.begin();
	e = m_exhausts.end();
	for (; i != e; ++i)
		i->Update();
}

void CCar::ClearExhausts()
{
	xr_vector<SExhaust>::iterator i, e;
	i = m_exhausts.begin();
	e = m_exhausts.end();
	for (; i != e; ++i)
		i->Clear();
}

bool CCar::Use(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos)
{
#ifdef CAR_NEW
	if (m_on_before_use_callback && strlen(m_on_before_use_callback))
	{
		::luabind::functor<bool> lua_function;
		if (ai().script_engine().functor(m_on_before_use_callback, lua_function))
		{
			if (!lua_function(lua_game_object(), pos, dir, foot_pos))
			{
				return false;
			}
		}
	}

    if (m_remote_control)
    {
        return true;
    }
#endif

	xr_map<u16, SDoor>::iterator i;

	if (!Owner())
	{
		if (Enter(pos, dir, foot_pos)) return true;
	}

	RQR.r_clear();
	collide::ray_defs Q(pos, dir, 3.f, CDB::OPT_CULL, collide::rqtObject); // CDB::OPT_ONLYFIRST CDB::OPT_ONLYNEAREST
	VERIFY(!fis_zero(Q.dir.square_magnitude()));
	if (g_pGameLevel->ObjectSpace.RayQuery(RQR, collidable.model, Q))
	{
		collide::rq_results& R = RQR;
		int y = R.r_count();
		for (int k = 0; k < y; ++k)
		{
			collide::rq_result* I = R.r_begin() + k;
			if (is_Door((u16)I->element, i))
			{
				bool front = i->second.IsFront(pos, dir);
				if ((Owner() && !front) || (!Owner() && front))i->second.Use();
				if (i->second.state == SDoor::broken) break;
				return false;
			}
		}
	}

	if (Owner())return Exit(pos, dir);

	return false;
}

bool CCar::DoorUse(u16 id)
{
	xr_map<u16, SDoor>::iterator i;
	if (is_Door(id, i))
	{
		i->second.Use();
		return true;
	}
	else
	{
		return false;
	}
}

bool CCar::DoorSwitch(u16 id)
{
	xr_map<u16, SDoor>::iterator i;
	if (is_Door(id, i))
	{
		i->second.Switch();
		return true;
	}
	else
	{
		return false;
	}
}

bool CCar::DoorClose(u16 id)
{
	xr_map<u16, SDoor>::iterator i;
	if (is_Door(id, i))
	{
		i->second.Close();
		return true;
	}
	else
	{
		return false;
	}
}

bool CCar::DoorOpen(u16 id)
{
	xr_map<u16, SDoor>::iterator i;
	if (is_Door(id, i))
	{
		i->second.Open();
		return true;
	}
	else
	{
		return false;
	}
}

void CCar::InitParabola()
{
	//float t1=(m_power_rpm-m_torque_rpm);
	//float t2=m_max_power/m_power_rpm;
	//m_c = t2* (3.f*m_power_rpm - 4.f*m_torque_rpm)/t1/2.f;
	//t2/=m_power_rpm;
	//m_a = -t2/t1/2.f;
	//m_b = t2*m_torque_rpm/t1;


	//m_c = m_max_power* (3.f*m_power_rpm - 4.f*m_torque_rpm)/(m_power_rpm-m_torque_rpm)/2.f/m_power_rpm;
	//m_a = -m_max_power/(m_power_rpm-m_torque_rpm)/m_power_rpm/m_power_rpm/2.f;
	//m_b = m_max_power*m_torque_rpm/(m_power_rpm-m_torque_rpm)/m_power_rpm/m_power_rpm;


	m_a = expf((m_power_rpm - m_torque_rpm) / (2.f * m_power_rpm)) * m_max_power / m_power_rpm;
	m_b = m_torque_rpm;
	m_c = _sqrt(2.f * m_power_rpm * (m_power_rpm - m_torque_rpm));
}

float CCar::Parabola(float rpm)
{
	//float rpm_2=rpm*rpm;
	//float value=(m_a*rpm_2*rpm_2*rpm_2+m_b*rpm_2+m_c)*rpm_2;
	float ex = (rpm - m_b) / m_c;
	float value = m_a * expf(-ex * ex) * rpm;
	if (value < 0.f) return 0.f;
	if (e_state_drive == neutral) value *= m_power_neutral_factor;
	return value;
}

float CCar::EnginePower()
{
	float value;
	value = Parabola(m_current_rpm);
	if (b_starting)
	{
		if (m_current_rpm < m_min_rpm)
		{
			value = Parabola(m_min_rpm);
		}
		else if (Device.dwTimeGlobal - m_dwStartTime > 1000) b_starting = false;
	}
	if (value > m_current_engine_power)
		return value * m_power_increment_factor + m_current_engine_power * (1.f - m_power_increment_factor);
	else
		return value * m_power_decrement_factor + m_current_engine_power * (1.f - m_power_decrement_factor);
}

float CCar::DriveWheelsMeanAngleRate()
{
	xr_vector<SWheelDrive>::iterator i, e;
	i = m_driving_wheels.begin();
	e = m_driving_wheels.end();
	float drive_speed = 0.f;
	for (; i != e; ++i)
	{
		drive_speed += i->ASpeed();
		//if(wheel_speed<drive_speed)drive_speed=wheel_speed;
	}
	// A helicopter (doc 137) has no driving wheels.
	return m_driving_wheels.empty() ? 0.f : drive_speed / m_driving_wheels.size();
}

float CCar::EngineDriveSpeed()
{
	//float wheel_speed,drive_speed=phInfinity;
	float calc_rpm = 0.f;
	if (b_transmission_switching)
	{
		if (netcoop::enabled())
		{
			const float wrpm = EngineRpmFromWheels();
			calc_rpm = (wrpm > m_min_rpm) ? wrpm : m_min_rpm;
			b_transmission_switching = false;
		}
		else
		{
			calc_rpm = m_max_rpm;
			if (m_current_rpm > m_power_rpm)
			{
				b_transmission_switching = false;
			}
		}
	}
	else
	{
		calc_rpm = EngineRpmFromWheels();

		if (!b_clutch && calc_rpm < m_min_rpm)
		{
			calc_rpm = m_min_rpm;
		}
		limit_above(calc_rpm, m_max_rpm);
	}
	// No clutch pedal is exposed in multiplayer. Slip the clutch while pulling
	// away instead of locking engine speed to near-stationary wheels on a hill.
	calc_rpm = netcoop_vehicle_dynamics::clutch_rpm(calc_rpm,
		netcoop_manual_controls() && b_engine_on && b_clutch && !m_speed_governed && fwp && !bkp && !brp && !m_netcoop_parking,
		m_min_rpm, m_torque_rpm, m_max_rpm);
	if (calc_rpm > m_current_rpm)
		return (1.f - m_rpm_increment_factor) * m_current_rpm + m_rpm_increment_factor * calc_rpm;
	else
		return (1.f - m_rpm_decrement_factor) * m_current_rpm + m_rpm_decrement_factor * calc_rpm;

	//if(drive_speed<phInfinity) return dFabs(drive_speed*m_current_gear_ratio);
	//else					  return 0.f;
}


void CCar::UpdateFuel(float time_delta)
{
	if (!b_engine_on) return;
	if (m_current_rpm > m_min_rpm)
		m_fuel -= time_delta * (m_current_rpm - m_min_rpm) * m_fuel_consumption;
	else
		m_fuel -= time_delta * m_min_rpm * m_fuel_consumption;
	if (m_fuel < EPS) StopEngine();
}

float CCar::AddFuel(float ammount)
{
	float free_space = m_fuel_tank - m_fuel;
	if (ammount < free_space)
	{
		m_fuel += ammount;
		return ammount;
	}
	else
	{
		m_fuel = m_fuel_tank;
		return free_space;
	}
}

void CCar::ResetKeys()
{
	bkp = false;
	fwp = false;
	lsp = false;
	rsp = false;
}


#undef   _USE_MATH_DEFINES

void CCar::OnEvent(NET_Packet& P, u16 type)
{
	inherited::OnEvent(P, type);
	CExplosive::OnEvent(P, type);

	//РѕР±СЂР°Р±РѕС‚РєР° СЃРѕРѕР±С‰РµРЅРёР№, РЅСѓР¶РЅС‹С… РґР»СЏ СЂР°Р±РѕС‚С‹ СЃ Р±Р°РіР°Р¶РЅРёРєРѕРј РјР°С€РёРЅС‹
	u16 id;
	switch (type)
	{
	case GE_OWNERSHIP_TAKE:
		{
			P.r_u16(id);
			CObject* O = Level().Objects.net_Find(id);
			if (GetInventory()->CanTakeItem(smart_cast<CInventoryItem*>(O)))
			{
				O->H_SetParent(this);
				GetInventory()->Take(smart_cast<CGameObject*>(O), false, false);
			}
			else
			{
				if (!O || !O->H_Parent() || (this != O->H_Parent())) return;
				NET_Packet P;
				u_EventGen(P, GE_OWNERSHIP_REJECT, ID());
				P.w_u16(u16(O->ID()));
				u_EventSend(P);
			}
		}
		break;
	case GE_OWNERSHIP_REJECT:
		{
			P.r_u16(id);
			CObject* O = Level().Objects.net_Find(id);

			bool just_before_destroy = !P.r_eof() && P.r_u8();
			O->SetTmpPreDestroy(just_before_destroy);
			GetInventory()->DropItem(smart_cast<CGameObject*>(O), just_before_destroy, just_before_destroy);
			//if(GetInventory()->DropItem(smart_cast<CGameObject*>(O), just_before_destroy)) 
			//{
			//	O->H_SetParent(0, just_before_destroy);
			//}
			//moved to DropItem
		}
		break;
	}
}

void CCar::ResetScriptData(void* P)
{
	CScriptEntity::ResetScriptData(P);
}

void CCar::PhDataUpdate(float step)
{
	// Lost Zone: a client's car is a replica of the server's; power, rpm and
	// steering come from the server (netcoop_replica_state). Computing them
	// from the fixed replica wheels stalled the engine on every client.
	if (netcoop::pure_client())
	{
		const float alpha = _min(1.f, _max(step, 0.001f) * 14.f);
		m_current_rpm += (m_netcoop_rpm - m_current_rpm) * alpha;
		m_steer_angle += (m_netcoop_steer - m_steer_angle) * alpha;
		const float temp_target = b_engine_on ? 0.65f : 0.f;
		m_netcoop_temp += (temp_target - m_netcoop_temp) * _min(1.f, _max(step, 0.001f) * 0.5f);
		return;
	}
	if (m_netcoop_heli.on)
	{
		netcoop_heli_step(step);
		return;
	}
#ifdef CAR_NEW
    if (m_car_drone)
    {
        m_car_drone->PhDataUpdate(step);
        return;
    }
#endif

	if (m_repairing)Revert();
	LimitWheels();
	// Stage 8: stabilize vehicle linear/angular velocity spikes & NaN/Inf on server
	// so curbs/props/uneven terrain never launch the chassis or rip Hinge2 wheels apart.
	if (netcoop::enabled() && !netcoop::pure_client() && m_pPhysicsShell && m_pPhysicsShell->isActive())
	{
		Fvector lv, av;
		m_pPhysicsShell->get_LinearVel(lv);
		m_pPhysicsShell->get_AngularVel(av);
		if (!_valid(lv) || !_valid(av))
		{
			m_pPhysicsShell->set_LinearVel(Fvector().set(0.f, 0.f, 0.f));
			m_pPhysicsShell->set_AngularVel(Fvector().set(0.f, 0.f, 0.f));
		}
		else
		{
			const float max_lin = 36.f;
			const float lmag = lv.magnitude();
			if (lmag > max_lin)
			{
				lv.mul(max_lin / lmag);
				m_pPhysicsShell->set_LinearVel(lv);
			}
			const float max_ang = 5.0f;
			const float amag = av.magnitude();
			if (amag > max_ang)
			{
				av.mul(max_ang / amag);
				m_pPhysicsShell->set_AngularVel(av);
			}
		}
	}
	UpdateFuel(step);


	//if(fwp)
	{
		UpdatePower();
		if (netcoop_vehicle_dynamics::stall_due(netcoop::enabled(), b_engine_on, b_starting,
			m_speed_governed, b_clutch, e_state_drive == neutral, m_current_rpm, m_min_rpm,
			step, m_netcoop_low_rpm_seconds))
		{
			if (netcoop::enabled()) Msg("[diag][vehicle] id=%u stalled after sustained low rpm=%.1f idle=%.1f seconds=%.2f", ID(), m_current_rpm, m_min_rpm, m_netcoop_low_rpm_seconds);
			Stall();
		}
	}

	if (bkp || (netcoop_manual_controls() && fwp && CurrentTransmission() == 0))
	{
		UpdateBack();
	}

	// UpdatePower above rewrites drive-axis torque on EVERY step. A single
	// HandBreak call on exit was overwritten immediately on shared drive/brake
	// wheels, so an unoccupied truck rolled away even with its engine off.
	// Drift & traction modulation: pulling handbrake while moving reduces rear
	// wheel lateral/longitudinal friction for controllable powerslides, while
	// keeping full parking brake torque when parked or slow.
	if (netcoop::enabled() && !m_netcoop_heli.on && m_pPhysicsShell && m_pPhysicsShell->isActive())
	{
		Fvector lv, av;
		m_pPhysicsShell->get_LinearVel(lv);
		m_pPhysicsShell->get_AngularVel(av);
		const float spd_xz = _sqrt(lv.x * lv.x + lv.z * lv.z);
		const bool drifting = (brp || m_netcoop_parking) && spd_xz > 4.0f;
		for (auto& bw : m_breaking_wheels)
		{
			if (!bw.pwheel) continue;
			bool is_steer = false;
			for (const auto& sw : m_steering_wheels)
			{
				if (sw.pwheel == bw.pwheel) { is_steer = true; break; }
			}
			const float base = bw.pwheel->collision_params.base_mu_factor > 0.f ? bw.pwheel->collision_params.base_mu_factor : 1.f;
			const float whp = bw.pwheel->GetWheelHealth();
			const float dmg_scale = (whp <= 1.f) ? 0.30f : (whp <= 50.f) ? 0.65f : 1.f;
			// Only reduce rear (non-steering) wheel grip during handbrake drift so front tires keep steering bite.
			const float drift_scale = (drifting && !is_steer) ? 0.42f : 1.f;
			bw.pwheel->collision_params.mu_factor = base * dmg_scale * drift_scale;
		}
		// Anti-roll bar + roll-rate damping + gentle speed downforce under full 9.81 m/s^2 gravity.
		if (CPhysicsElement* root_el = m_pPhysicsShell->get_ElementByStoreOrder(0))
		{
			if (root_el->isActive() && !root_el->isFixed() && XFORM().j.y > 0.55f && spd_xz > 2.0f)
			{
				const float mass = m_pPhysicsShell->getMass();
				const float bank = XFORM().i.y; // roll tilt
				const float roll_vel = av.dotproduct(XFORM().k);
				const float anti_roll = _max(-mass * 18.f, _min(mass * 18.f, (-bank * 14.f - roll_vel * 4.5f) * mass));
				Fvector torque;
				torque.mul(XFORM().k, anti_roll);
				if (_valid(torque))
					root_el->applyTorque(torque.x, torque.y, torque.z);
				const float downforce = -0.012f * mass * _min(spd_xz * spd_xz, 900.f);
				if (_valid(downforce))
					root_el->applyForce(0.f, downforce, 0.f);
			}
		}
	}
	if (brp || (netcoop::enabled() && netcoop_parking_brake()))
		HandBreak();
	//////////////////////////////////////////////////////////
	for (int k = 0; k < (int)m_doors_update.size(); ++k)
	{
		SDoor* D = m_doors_update[k];
		if (!D->update)
		{
			m_doors_update.erase(m_doors_update.begin() + k);
			--k;
		}
		else
		{
			D->Update();
		}
	}

	// DCP's DT-75 has drive/brake wheels but no steering-wheel joint.
	// The wheel list is optional (as for helicopters): never dereference end.
	m_steer_angle = m_steering_wheels.empty() ? 0.f :
		m_steering_wheels.begin()->GetSteerAngle() * 0.1f + m_steer_angle * 0.9f;
	VERIFY(_valid(m_steer_angle));
}

BOOL CCar::UsedAI_Locations()
{
	return (FALSE);
}

u16 CCar::DriverAnimationType()
{
	return m_driver_anim_type;
}

void CCar::HideExplosive()
{
	if (!CPHDestroyable::CanDestroy())
	{
		// Keep exploded cars and helicopters visible and solid as burnt/smoking wrecks
		// instead of making them vanish into thin air.
		m_bAlreadyHidden = true;
		return;
	}
	CExplosive::HideExplosive();
}

void CCar::OnAfterExplosion()
{
	// Keep the smoking/burnt hulk in the world when no separate destroyed_visual
	// replacement exists; do NOT call CExplosive::OnAfterExplosion() -> DestroyObject().
	if (m_pExpParticle)
	{
		CParticlesObject::Destroy(m_pExpParticle);
		m_pExpParticle = nullptr;
	}
	if (!CPHDestroyable::CanDestroy())
		m_damage_particles.Play2(this);
}

void CCar::OnBeforeExplosion()
{
	b_exploded = true;
	m_netcoop_totalled = true;
	StopEngine();
	m_fuel = 0.f;
	m_lights.TurnOffHeadLights();
	if (CPHDestroyable::CanDestroy())
		setEnabled(FALSE);
}

void CCar::CarExplode()
{
	if (b_exploded) return;
	CPHSkeleton::SetNotNeedSave();
	if (m_car_weapon)m_car_weapon->Action(CCarWeapon::eWpnActivate, 0);
	m_lights.TurnOffHeadLights();
	b_exploded = true;
	// Detach/break all doors, hood, trunk, and blast wheels/doors outward so
	// the vehicle physically breaks apart on explosion. Only run on authoritative
	// physics (never on a pure client replica whose chassis body is fixed/kinematic).
	if (!netcoop::pure_client() && m_pPhysicsShell && m_pPhysicsShell->isActive())
	{
		const Fvector origin = Position();
		for (auto& d : m_doors)
		{
			d.second.Break();
			if (CPhysicsElement* el = m_pPhysicsShell->get_Element(d.first))
			{
				if (el->isActive() && !el->isFixed())
				{
					Fvector p = origin, dir;
					el->GetGlobalPositionDynamic(&p);
					dir.sub(p, origin);
					dir.y += 0.6f;
					if (!_valid(dir) || dir.square_magnitude() < EPS_S) dir.set(0.f, 1.f, 0.f);
					dir.normalize();
					el->applyImpulse(dir, _min(el->getMass(), 80.f) * 14.f);
				}
			}
		}
		for (auto& w : m_wheels_map)
		{
			if (CPhysicsElement* el = m_pPhysicsShell->get_Element(w.first))
			{
				if (el->isActive() && !el->isFixed())
				{
					Fvector p = origin, dir;
					el->GetGlobalPositionDynamic(&p);
					dir.sub(p, origin);
					dir.y += 0.4f;
					if (!_valid(dir) || dir.square_magnitude() < EPS_S) dir.set(0.f, 1.f, 0.f);
					dir.normalize();
					el->applyImpulse(dir, _min(el->getMass(), 60.f) * 10.f);
				}
			}
		}
	}
	CExplosive::GenExplodeEvent(Position(), Fvector().set(0.f, 1.f, 0.f));

	CActor* A = OwnerActor();
	if (A)
	{
		A->use_HolderEx(0, false);
		if (A->g_Alive() <= 0.f)A->character_physics_support()->movement()->DestroyCharacter();
	}

	if (CPHDestroyable::CanDestroy())
		CPHDestroyable::Destroy(ID(), "physic_destroyable_object");

#ifdef CAR_NEW
	StopEngine();
#endif
}

//void CCar::object_contactCallbackFun(bool& do_colide,dContact& c,SGameMtl * ,SGameMtl * )
//{
//
//	dxGeomUserData *l_pUD1 = NULL;
//	dxGeomUserData *l_pUD2 = NULL;
//	l_pUD1 = PHRetrieveGeomUserData(c.geom.g1);
//	l_pUD2 = PHRetrieveGeomUserData(c.geom.g2);
//
//	if(! l_pUD1) return;
//	if(!l_pUD2) return;
//
//	CEntityAlive* capturer=smart_cast<CEntityAlive*>(l_pUD1->ph_ref_object);
//	if(capturer)
//	{
//		CPHCapture* capture=capturer->m_PhysicMovementControl->PHCapture();
//		if(capture)
//		{
//			if(capture->m_taget_element->PhysicsRefObject()==l_pUD2->ph_ref_object)
//			{
//				do_colide = false;
//				capture->m_taget_element->Enable();
//				if(capture->e_state==CPHCapture::cstReleased) capture->ReleaseInCallBack();
//			}
//
//		}
//
//
//	}
//
//	capturer=smart_cast<CEntityAlive*>(l_pUD2->ph_ref_object);
//	if(capturer)
//	{
//		CPHCapture* capture=capturer->m_PhysicMovementControl->PHCapture();
//		if(capture)
//		{
//			if(capture->m_taget_element->PhysicsRefObject()==l_pUD1->ph_ref_object)
//			{
//				do_colide = false;
//				capture->m_taget_element->Enable();
//				if(capture->e_state==CPHCapture::cstReleased) capture->ReleaseInCallBack();
//			}
//
//		}
//
//	}
//}

template <class T>
IC void CCar::fill_wheel_vector(LPCSTR S, xr_vector<T>& type_wheels)
{
	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	string64 S1;
	int count = _GetItemCount(S);
	for (int i = 0; i < count; ++i)
	{
		_GetItem(S, i, S1);

		u16 bone_id = pKinematics->LL_BoneID(S1);

		type_wheels.push_back(T());
		T& twheel = type_wheels.back();


		BONE_P_PAIR_IT J = bone_map.find(bone_id);
		if (J == bone_map.end())
		{
			bone_map.insert(mk_pair(bone_id, physicsBone()));


			SWheel& wheel = (m_wheels_map.insert(mk_pair(bone_id, SWheel(this)))).first->second;
			wheel.bone_id = bone_id;
			twheel.pwheel = &wheel;
			wheel.Load(S1);
			twheel.Load(S1);
		}
		else
		{
			twheel.pwheel = &(m_wheels_map.find(bone_id))->second;
			twheel.Load(S1);
		}
	}
}

IC void CCar::fill_exhaust_vector(LPCSTR S, xr_vector<SExhaust>& exhausts)
{
	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	string64 S1;
	int count = _GetItemCount(S);
	for (int i = 0; i < count; ++i)
	{
		_GetItem(S, i, S1);

		u16 bone_id = pKinematics->LL_BoneID(S1);

		exhausts.emplace_back(this);
		SExhaust& exhaust = exhausts.back();
		exhaust.bone_id = bone_id;

		BONE_P_PAIR_IT J = bone_map.find(bone_id);
		if (J == bone_map.end())
		{
			bone_map.insert(mk_pair(bone_id, physicsBone()));
		}
	}
}

IC void CCar::fill_doors_map(LPCSTR S, xr_map<u16, SDoor>& doors)
{
	IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
	string64 S1;
	int count = _GetItemCount(S);
	for (int i = 0; i < count; ++i)
	{
		_GetItem(S, i, S1);

		u16 bone_id = pKinematics->LL_BoneID(S1);
		SDoor door(this);
		door.bone_id = bone_id;
		doors.insert(mk_pair(bone_id, door));
		BONE_P_PAIR_IT J = bone_map.find(bone_id);
		if (J == bone_map.end())
		{
			bone_map.insert(mk_pair(bone_id, physicsBone()));
		}
	}
}

DLL_Pure* CCar::_construct()
{
	inherited::_construct();
	CScriptEntity::_construct();
	return (this);
}

u16 CCar::Initiator()
{
	if (g_Alive() && Owner())
	{
		return Owner()->ID();
	}
		//else if(CExplosive::Initiator()!=u16(-1))return CExplosive::Initiator();
	else return ID();
}

float CCar::RefWheelMaxSpeed()
{
	return m_max_rpm / m_current_gear_ratio;
}

float CCar::DriveRefSpeed()
{
	if (!m_speed_governed) return RefWheelMaxSpeed();
	float max_w = _abs(RefWheelMaxSpeed());
	float w = m_target_speed / m_ref_radius;
	if (w > max_w) return max_w;
	if (w < -max_w) return -max_w;
	return w;
}

void CCar::SetTargetSpeed(float mps)
{
	m_target_speed = mps;
	m_speed_governed = true;
}

void CCar::ClearTargetSpeed()
{
	m_speed_governed = false;
}

float CCar::GetWheelFriction()
{
	if (m_wheels_map.empty()) return 0.f;
	return m_wheels_map.begin()->second.collision_params.mu_factor;
}

void CCar::SetWheelFriction(float mu_factor)
{
	xr_map<u16, SWheel>::iterator i = m_wheels_map.begin(), e = m_wheels_map.end();
	for (; i != e; ++i)
		i->second.collision_params.mu_factor = mu_factor;
}

void CCar::SetThrottle(float k)
{
	m_throttle = (k < 0.f) ? 0.f : (k > 1.f ? 1.f : k);
}

float CCar::EngineCurTorque()
{
	return netcoop_vehicle_dynamics::engine_torque(m_current_engine_power, m_current_rpm);
}

float CCar::RefWheelCurTorque()
{
	if (b_transmission_switching) return 0.f;
	return EngineCurTorque() * ((m_current_gear_ratio < 0.f) ? -m_current_gear_ratio : m_current_gear_ratio);
}

void CCar::GetRayExplosionSourcePos(Fvector& pos)
{
	random_point_in_object_box(pos, this);
}

void CCar::net_Relcase(CObject* O)
{
	CExplosive::net_Relcase(O);
	inherited::net_Relcase(O);
	if (m_memory)
		m_memory->remove_links(O);
}

void CCar::ASCUpdate()
{
	for (u16 i = 0; i < cAsCallsnum; ++i)
	{
		EAsyncCalls c = EAsyncCalls(1 << i);
		if (async_calls.test(u16(c)))ASCUpdate(c);
	}
}

void CCar::ASCUpdate(EAsyncCalls c)
{
	async_calls.set(u16(c),FALSE);
	switch (c)
	{
	case ascSndTransmission: m_car_sound->TransmissionSwitch();
		break;
	case ascSndStall: m_car_sound->Stop();
		break;
	case ascExhoustStop: StopExhausts();
		break;
	default: NODEFAULT;
	}
}

void CCar::AscCall(EAsyncCalls c)
{
	async_calls.set(u16(c),TRUE);
}

bool CCar::CanRemoveObject()
{
	return CExplosive::IsExploded() && !CExplosive::IsSoundPlaying();
}

void CCar::SetExplodeTime(u32 et)
{
	CDelayedActionFuse::Initialize(float(et) / 1000.f, CDamagableItem::DamageLevelToHealth(2));
}

u32 CCar::ExplodeTime()
{
	if (CDelayedActionFuse::isInitialized())
		return u32(CDelayedActionFuse::Time()) * 1000;
	else return 0;
}

void CCar::Die(CObject* who)
{
	inherited::Die(who);
	CarExplode();
}

Fvector CCar::ExitVelocity()
{
	CPhysicsShell* P = PPhysicsShell();
	if (!P || !P->isActive())return Fvector().set(0, 0, 0);
	CPhysicsElement* E = P->get_ElementByStoreOrder(0);
	Fvector v = ExitPosition();
	E->GetPointVel(v, v);
	//dBodyGetPointVel(E->get_body(),v.x,v.y,v.z,cast_fp(v));
	return v;
}

/************************************************** added by Ray Twitty (aka Shadows) START **************************************************/
#ifdef ENABLE_CAR
// РїРѕР»СѓС‡РёС‚СЊ Рё Р·Р°РґР°С‚СЊ С‚РµРєСѓС‰РµРµ РєРѕР»РёС‡РµСЃС‚РІРѕ С‚РѕРїР»РёРІР°
float CCar::GetfFuel()
{
	return m_fuel;
}

void CCar::SetfFuel(float fuel)
{
	m_fuel = fuel;
}

// РїРѕР»СѓС‡РёС‚СЊ Рё Р·Р°РґР°С‚СЊ СЂР°Р·РјРµСЂ С‚РѕРїР»РёРІРЅРѕРіРѕ Р±Р°РєР° 
float CCar::GetfFuelTank()
{
	return m_fuel_tank;
}

void CCar::SetfFuelTank(float fuel_tank)
{
	m_fuel_tank = fuel_tank;
}

// РїРѕР»СѓС‡РёС‚СЊ Рё Р·Р°РґР°С‚СЊ РІРµР»РёС‡РёРЅСѓ РїРѕС‚СЂРµР±Р»РµРЅРёРµ С‚РѕРїР»РёРІР°
float CCar::GetfFuelConsumption()
{
	return m_fuel_consumption;
}

void CCar::SetfFuelConsumption(float fuel_consumption)
{
	m_fuel_consumption = fuel_consumption;
}

// РїСЂРёР±Р°РІРёС‚СЊ РёР»Рё СѓР±Р°РІРёС‚СЊ РєРѕР»РёС‡РµСЃС‚РІРѕ С‚РѕРїР»РёРІР°
void CCar::ChangefFuel(float fuel)
{
	if (m_fuel + fuel < 0)
	{
		m_fuel = 0;
		return;
	}

	if (fuel < m_fuel_tank - m_fuel)
	{
		m_fuel += fuel;
	}
	else
	{
		m_fuel = m_fuel_tank;
	}
}

// РїСЂРёР±Р°РІРёС‚СЊ РёР»Рё СѓР±Р°РІРёС‚СЊ Р¶РёР·РЅРµР№ :)
void CCar::ChangefHealth(float health)
{
	float current_health = GetfHealth();
	if (current_health + health < 0)
	{
		SetfHealth(0);
		return;
	}

	if (health < 1 - current_health)
	{
		SetfHealth(current_health + health);
	}
	else
	{
		SetfHealth(1);
	}
}

// Р°РєС‚РёРІРµРЅ Р»Рё СЃРµР№С‡Р°СЃ РґРІРёРіР°С‚РµР»СЊ
bool CCar::isActiveEngine()
{
	return b_engine_on;
}
#endif
/*************************************************** added by Ray Twitty (aka Shadows) END ***************************************************/
Fvector CCar::ExitPosition()
{
	if (!m_doors.empty())m_doors.begin()->second.GetExitPosition(m_exit_position);
	else m_exit_position.set(Position());
	return m_exit_position;
}
// ---------------------------------------------------------------------------
// Lost Zone multiplayer (doc 100): the server drives with the driver's keys.
// ---------------------------------------------------------------------------
void CCar::netcoop_drive(u8 keys)
{
	// Normalize before computing edges. A pedal held while the engine is off
	// must generate a fresh press after manual ignition, never call Starter.
	if (!m_netcoop_heli.on && !b_engine_on)
		keys &= ~netcoop_key_forward; // S remains a working brake with the engine off.
	const u8 changed = keys ^ m_netcoop_keys;
	if (!changed)
		return;
	if (m_netcoop_heli.on)
	{
		// Collective and ignition are separate controls, as in ground vehicles.
		m_netcoop_keys = keys;
		PPhysicsShell()->Enable();
		return;
	}
	struct KeyMap { u8 bit; void (CCar::*press)(); void (CCar::*release)(); };
	static const KeyMap map[] = {
		{netcoop_key_forward, &CCar::PressForward, &CCar::ReleaseForward},
		{netcoop_key_back, &CCar::PressBack, &CCar::ReleaseBack},
		{netcoop_key_left, &CCar::PressLeft, &CCar::ReleaseLeft},
		{netcoop_key_right, &CCar::PressRight, &CCar::ReleaseRight},
		{netcoop_key_handbrake, &CCar::PressBreaks, &CCar::ReleaseBreaks},
	};
	// Releases first, so a key swapped in the same packet presses cleanly.
	for (const KeyMap& key : map)
		if ((changed & key.bit) && !(keys & key.bit))
			(this->*key.release)();
	for (const KeyMap& key : map)
		if ((changed & key.bit) && (keys & key.bit))
			(this->*key.press)();
	m_netcoop_keys = keys;
	if (keys)
		PPhysicsShell()->Enable();
}

void CCar::netcoop_engage(bool driver)
{
	m_netcoop_heli.pilot = driver;
	if (driver)
	{
		// What attach_Actor does for the single-player driver.
		PPhysicsShell()->Enable();
		processing_activate();
		if (netcoop_manual_controls())
		{
			Unclutch(); NeutralDrive();
			if (m_netcoop_parking) HandBreak(); else ReleaseHandBreak();
		}
		else ReleaseHandBreak();
		return;
	}
	netcoop_drive(0);
	NeutralDrive();
	Unclutch();
	ResetKeys();
	StopEngine();
	if (!netcoop_manual_controls() || m_netcoop_parking) HandBreak(); else ReleaseHandBreak();
	m_current_rpm = m_min_rpm;
}

void CCar::netcoop_toggle(u8 what)
{
	if (what == 0)
	{
		if (b_engine_on) StopEngine();
		else StartEngine();
	}
	else if (what == 1)
	{
		m_lights.SwitchHeadLights();
		m_netcoop_lights = !m_netcoop_lights;
	}
	else if(what==2) netcoop_heli_toggle_gear();
	else if (netcoop_manual_controls())
	{
		if (what == 3 || what == 4) netcoop_shift(what == 3);
		else if (what == 5)
		{
			m_netcoop_parking = !m_netcoop_parking;
			if (m_netcoop_parking) { Unclutch(); NeutralDrive(); HandBreak(); }
			else
			{
				if (!brp) ReleaseHandBreak();
				if (fwp && b_engine_on && !bkp && !brp) { Clutch(); Drive(); }
			}
		}
	}
}

bool CCar::netcoop_manual_controls() const
{
	return netcoop::enabled() && !m_netcoop_heli.on;
}

void CCar::netcoop_shift(bool up)
{
	if (!netcoop_manual_controls() || m_gear_ratious.size() < 2 ||
		(m_netcoop_shift_at && Device.dwTimeGlobal - m_netcoop_shift_at < 200)) return;
	const size_t current = CurrentTransmission();
	if (current >= m_gear_ratious.size()) return;
	const size_t last = m_gear_ratious.size() - 1;
	const size_t next = up ? (current < last ? current + 1 : current) : (current ? current - 1 : 0);
	if (next == current) return;
	// Reverse is selected deliberately at a standstill, never by releasing S.
	if (current == 0 || next == 0)
	{
		Fvector velocity;
		if (!PPhysicsShell()) return;
		PPhysicsShell()->get_LinearVel(velocity);
		if (!_valid(velocity) || velocity.square_magnitude() > .25f) return;
	}
	Unclutch(); NeutralDrive();
	Transmission(next);
	m_netcoop_shift_at = Device.dwTimeGlobal;
	if (fwp && b_engine_on && !bkp && !brp && !m_netcoop_parking) { Clutch(); Drive(); }
}

u16 CCar::netcoop_door_bone(u16 hit)
{
	IKinematics* model=smart_cast<IKinematics*>(Visual());
	if(!model)return BI_NONE;
	for(u16 depth=0;hit<model->LL_BoneCount() && depth<model->LL_BoneCount();++depth) {
		xr_map<u16,SDoor>::iterator door;
		if(is_Door(hit,door))return hit;
		hit=model->LL_GetData(hit).GetParentID();
	}
	return BI_NONE;
}

u16 CCar::netcoop_nearest_entry_door(const Fvector& local)
{
	IKinematics* model=smart_cast<IKinematics*>(Visual());
	if(!model) return BI_NONE;
	CInifile* ini=model->LL_UserData();
	u16 found=BI_NONE;float nearest=2.5f*2.5f;
	for(const auto& door:m_doors) {
		const u16 id=door.first;
		if(ini && READ_IF_EXISTS(ini,r_bool,model->LL_GetData(id).name.c_str(),"non_enterable",false)) continue;
		const float distance=model->LL_GetTransform(id).c.distance_to_sqr(local);
		if(distance<nearest) {nearest=distance;found=id;}
	}
	return found;
}

u64 CCar::netcoop_broken_glass()
{
	u64 mask=0;IKinematics* model=smart_cast<IKinematics*>(Visual());
	if(model)for(u16 id=0;id<model->LL_BoneCount() && id<64;++id) {
		LPCSTR name=model->LL_GetData(id).name.c_str();
		if((strstr(name,"glass") || strstr(name,"window")) && !model->LL_GetBoneVisible(id))mask|=u64(1)<<id;
	}
	return mask;
}

void CCar::netcoop_glass_state(u64 mask)
{
	IKinematics* model=smart_cast<IKinematics*>(Visual());
	if(!model)return;
	bool changed = false;
	for(u16 id=0;id<model->LL_BoneCount() && id<64;++id) {
		LPCSTR name=model->LL_GetData(id).name.c_str();
		if(!(strstr(name,"glass") || strstr(name,"window"))) continue;
		const bool want_visible = (mask & (u64(1)<<id)) == 0;
		const bool was_visible = model->LL_GetBoneVisible(id) != FALSE;
		if (was_visible != want_visible) {
			model->LL_SetBoneVisible(id, want_visible ? TRUE : FALSE, FALSE);
			changed = true;
			if (!want_visible && !g_dedicated_server) {
				Fmatrix bm;
				bm.mul_43(XFORM(), model->LL_GetTransform(id));
				if (CParticlesObject* ps = CParticlesObject::Create("hit_fx\\hit_glass_01", TRUE)) {
					ps->UpdateParent(bm, zero_vel);
					ps->Play(false);
				}
			}
		}
	}
	if (changed) model->CalculateBones_Invalidate();
}

void CCar::netcoop_replica_hud(float speed_kmh, float fuel_frac, u16 gear_idx)
{
	m_netcoop_speed_kmh = _valid(speed_kmh) ? speed_kmh : 0.f;
	m_netcoop_fuel_frac = _valid(fuel_frac) ? _max(0.f, _min(1.f, fuel_frac)) : 0.f;
	m_netcoop_gear_idx = gear_idx;
}

bool CCar::netcoop_repair(float health_add, bool fix_parts)
{
	if (m_netcoop_totalled || b_exploded || CPHDestroyable::Destroyed())
		return false;
	const float next_hp = _max(0.05f, _min(1.f, GetfHealth() + _max(0.f, health_add)));
	SetfHealth(next_hp);
	if (next_hp > 0.66f)
	{
		m_damage_particles.Stop1(this);
		m_damage_particles.Stop2(this);
	}
	else if (next_hp > 0.33f)
	{
		m_damage_particles.Stop2(this);
	}
	if (fix_parts)
	{
		for (auto& w : m_wheels_map)
		{
			w.second.SetHealth(100.f);
			if (w.second.collision_params.base_mu_factor > 0.f)
				w.second.collision_params.mu_factor = w.second.collision_params.base_mu_factor;
		}
		if (m_netcoop_heli.on)
			m_netcoop_heli.tail_health = 1.f;
		if (IKinematics* K = smart_cast<IKinematics*>(Visual()))
		{
			bool restored = false;
			for (u16 id = 0; id < K->LL_BoneCount() && id < 64; ++id)
			{
				LPCSTR name = K->LL_GetData(id).name.c_str();
				if ((strstr(name, "glass") || strstr(name, "window")) && !K->LL_GetBoneVisible(id))
				{
					K->LL_SetBoneVisible(id, TRUE, FALSE);
					restored = true;
				}
			}
			if (restored) K->CalculateBones_Invalidate();
		}
	}
	return true;
}

u8 CCar::netcoop_aux_lights()
{
	if(netcoop::pure_client())return m_netcoop_aux_lights;
	u8 flags=u8((b_breaks ? 1:0) | (b_engine_on && m_current_transmission_num==0 ? 2:0));
	IKinematics* model=smart_cast<IKinematics*>(Visual());
	CInifile* ini=model ? model->LL_UserData():nullptr;
	LPCSTR doors=ini ? READ_IF_EXISTS(ini,r_string,"lights","indoorlightdoors",""):"";
	for(u32 i=0;doors[0] && i<_GetItemCount(doors);++i) {
		string64 name;_GetItem(doors,i,name);_Trim(name);
		const auto door=m_doors.find(model->LL_BoneID(name));
		if(door!=m_doors.end() && door->second.state!=SDoor::closed && door->second.state!=SDoor::broken) {flags|=4;break;}
	}
	return flags;
}

void CCar::netcoop_replica_state(bool engine, bool lights, float rpm, float steer)
{
	if (engine != b_engine_on)
	{
		if (engine)
		{
			// The replica has no fuel of its own; the server spends it.
			if (m_fuel < EPS) m_fuel = 1.f;
			StartEngine();
		}
		else
			StopEngine();
	}
	if (lights != m_netcoop_lights)
	{
		m_lights.SwitchHeadLights();
		m_netcoop_lights = lights;
	}
	m_netcoop_rpm = rpm;
	m_netcoop_steer = steer;
}

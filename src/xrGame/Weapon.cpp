////////////////////////////////////////////////////////////////////////////
//	Modified by Axel DominatoR
//	Last updated: 13/08/2015
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "ai_space.h"
#include "script_engine.h"
#include "Weapon.h"
#include "ParticlesObject.h"
#include "entity_alive.h"
#include "inventory_item_impl.h"
#include "inventory.h"
#include "xrserver_objects_alife_items.h"
#include "actor.h"
#include "actoreffector.h"
#include "level.h"
#include "xr_level_controller.h"
#include "game_cl_base.h"
#include "../Include/xrRender/Kinematics.h"
#include "ai_object_location.h"
#include "../xrphysics/mathutils.h"
#include "object_broker.h"
#include "player_hud.h"
#include "gamepersistent.h"
#include "effectorFall.h"
#include "debug_renderer.h"
#include "static_cast_checked.hpp"
#include "clsid_game.h"
#include "weaponBinocularsVision.h"
#include "ui/UIWindow.h"
#include "ui/UIXmlInit.h"
#include "Torch.h"
#include "../xrCore/vector.h"
#include "ActorNightVision.h"
#include "HUDManager.h"
#include "WeaponMagazinedWGrenade.h"
#include "WeaponKnife.h"
#include "../xrEngine/GameMtlLib.h"
#include "../Layers/xrRender/xrRender_console.h"
#include "pch_script.h"
#include "netcoop.h"
#include "script_game_object.h"
#include "ai/stalker/ai_stalker.h"
#include "../xrEngine/bone.h"

#define ROTATION_TIME			0.25f

// Scope shader constants and camera effects belong to the viewing player.
// Replica state changes also call ZoomIn/ZoomOut when other players switch
// weapons; they must not reset this player's lens or depth of field.
static bool owns_view_effects(CWeapon* weapon)
{
	return !netcoop::enabled() || (g_pGameLevel && weapon->H_Parent() == Level().CurrentViewEntity());
}


float f_weapon_deterioration = 1.0f;
extern CUIXml* pWpnScopeXml;

//////////
extern float scope_radius;

Flags32 zoomFlags = {};
extern float n_zoom_step_count;
float sens_multiple = 1.0f;
float hud_fov_aim_multiplier = 1.0f;

extern int g_nearwall;

BOOL g_use_non_linear_inertia = TRUE;

float CWeapon::SDS_Radius(bool alt) {
	// hack for GL to always return 0, fix later
	if (m_zoomtype == 2)
		return 0.0;

	shared_str scope_tex_name;
	if (zoomFlags.test(SDS))
	{
		if (0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) && m_scopes.size())
		{
			scope_tex_name = alt ? m_secondary_scope_tex_name : m_primary_scope_tex_name;
		}
		else
		{
			scope_tex_name = alt ? m_secondary_scope_tex_name : m_primary_scope_tex_name;

			// demonized: ugly hack to fix stuck scope texture on old scopes system
			if (!READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture", NULL)) {
				scope_tex_name = NULL;
			}
		}

		if (scope_tex_name != 0) {
			auto item = listScopeRadii.find(scope_tex_name);
			if (item != listScopeRadii.end()) {
				return item->second;
			}
			else {
				return 0.0;
			}
		}
		else {
			return 0.0;
		}
	} else {
		return 0.0;
	}
}

//////////

CWeapon::CWeapon()
{
	SetState(eHidden);
	SetNextState(eHidden);
	m_sub_state = eSubstateReloadBegin;
	m_bTriStateReload = false;
	SetDefaults();

	m_Offset.identity();
	m_StrapOffset.identity();
	dwXF_Frame = dwFP_Frame = u32(-1);
	isGrenadeLauncherActive = false;
	
	m_iAmmoCurrentTotal = 0;
	m_BriefInfo_CalcFrame = 0;

	iAmmoElapsed = -1;
	iMagazineSize = -1;
	m_ammoType = 0;

	eHandDependence = hdNone;
	m_APk = 1.0f;

	m_zoom_params.m_fCurrentZoomFactor = g_fov;
	m_zoom_params.m_fZoomRotationFactor = 0.f;
	m_zoom_params.m_pVision = NULL;
	m_zoom_params.m_pNight_vision = NULL;
	m_zoom_params.m_fSecondVPFovFactor = 0.0f;

	m_altAimPos = false;
	m_zoomtype = 0;

	m_pCurrentAmmo = NULL;

	m_pFlameParticles2 = NULL;
	m_sFlameParticles2 = NULL;

	m_fCurrentCartirdgeDisp = 1.f;

	m_strap_bone0 = 0;
	m_strap_bone1 = 0;
	m_StrapOffset.identity();
	m_strapped_mode = false;
	m_can_be_strapped = false;
	m_ef_main_weapon_type = u32(-1);
	m_ef_weapon_type = u32(-1);
	m_UIScope = NULL;
	m_set_next_ammoType_on_reload = undefined_ammo_type;
	m_crosshair_inertion = 0.f;
	m_activation_speed_is_overriden = false;
	m_cur_scope = 0;
	m_bRememberActorNVisnStatus = false;
	m_fLR_ShootingFactor = 0.f;
	m_fUD_ShootingFactor = 0.f;
	m_fBACKW_ShootingFactor = 0.f;
	m_bCanBeLowered = false;
	m_fSafeModeRotateTime = 0.f;
	bClearJamOnly = false;

	bHasBulletsToHide = false;
	bullet_cnt = 0;
	IsCustomReloadAvaible = false;
	temperature = 0.f;	//--DSR-- SilencerOverheat
}

extern int scope_2dtexactive; //crookr
CWeapon::~CWeapon()
{
	xr_delete(m_UIScope);
	delete_data(m_scopes);
}

void CWeapon::Hit(SHit* pHDS)
{
	inherited::Hit(pHDS);
}

bool CWeapon::netcoop_back_carried() const
{
	if (!netcoop::enabled() || getDestroy() || GetAmmoMagSize() <= 0 || !H_Parent()) return false;
	const CEntityAlive* entity = smart_cast<const CEntityAlive*>(H_Parent());
	const CInventoryOwner* owner = smart_cast<const CInventoryOwner*>(H_Parent());
	if (!entity || !entity->g_Alive() || !owner || m_pInventory != &owner->inventory() || owner->attached(this)) return false;
	if (CurrPlace() != eItemPlaceSlot || (CurrSlot() != INV_SLOT_2 && CurrSlot() != INV_SLOT_3) ||
		owner->inventory().ItemFromSlot(CurrSlot()) != this) return false;
	if (owner->inventory().ActiveItem() != this) return true;
	// AI keeps its strapped gun in the active slot. Actors take the selected
	// weapon into their hands; never copy an old NPC strap flag onto a player.
	return smart_cast<const CAI_Stalker*>(H_Parent()) && can_be_strapped() && strapped_mode();
}

bool CWeapon::netcoop_back_transform(Fmatrix& transform) const
{
	if (!netcoop_back_carried() || !Visual()) return false;
	IKinematics* skeleton = smart_cast<IKinematics*>(H_Parent()->Visual());
	if (!skeleton) return false;
	const u16 bone = skeleton->LL_BoneID("bip01_spine2");
	const u16 count = skeleton->LL_BoneCount();
	if (bone == BI_NONE || bone >= count) return false;
	skeleton->CalculateBones(TRUE);

	// Cancel the bone's bind orientation, not its current animation. Different
	// outfits use different bone axes; their animated torso delta stays intact.
	Fmatrix bind = skeleton->LL_GetData(bone).bind_transform;
	u16 parent = skeleton->LL_GetData(bone).GetParentID();
	for (u16 depth = 0; parent != BI_NONE; ++depth)
	{
		if (parent >= count || depth >= count) return false;
		Fmatrix next;
		next.mul_43(skeleton->LL_GetData(parent).bind_transform, bind);
		bind = next;
		parent = skeleton->LL_GetData(parent).GetParentID();
	}
	if (!_valid(bind) || fis_zero(DET(bind))) return false;
	Fmatrix inverse, torso;
	inverse.invert(bind);
	const Fmatrix& animated = skeleton->LL_GetTransform(bone);
	if (!_valid(animated) || fis_zero(DET(animated))) return false;
	torso.mul_43(animated, inverse);
	torso.c = animated.c;

	Fvector center, half;
	Visual()->getVisData().box.get_CD(center, half);
	if (!_valid(center) || !_valid(half) || center.square_magnitude() > 100.f ||
		half.x < 0.f || half.y < 0.f || half.z < .025f || half.x > 5.f || half.y > 5.f || half.z > 5.f) return false;
	const float side = CurrSlot() == INV_SLOT_2 ? -1.f : 1.f;
	const bool pistol = IsSingleHanded();
	const float tilt = pistol ? 0.f : side * .25f;
	const float vertical = pistol ? 1.f : .968245837f;
	Fvector right, normal, barrel, mount, rotated;
	right.set(vertical, -tilt, 0.f);
	normal.set(0.f, 0.f, -1.f);
	barrel.set(tilt, vertical, 0.f);
	// Spine2 is at the shoulders: putting the model centre there leaves half
	// the rifle above the head. Keep its highest corner 12 cm above that bone
	// and the body against the back. Pistols remain on the hip.
	const float upper_extent = half.z * vertical + half.x * _abs(tilt);
	mount.set(side * (pistol ? .18f : .14f), pistol ? -.35f : .12f - upper_extent, pistol ? -.19f : -.14f);
	Fmatrix local, world;
	local.set(right, normal, barrel, mount);
	// Model origins differ by tens of centimetres across GAMMA weapons.
	// Mount the actual model centre so those offsets cannot throw it away.
	local.transform_dir(rotated, center);
	local.c.sub(mount, rotated);
	world.mul_43(H_Parent()->XFORM(), torso);
	transform.mul_43(world, local);
	return _valid(transform) && !fis_zero(DET(transform));
}

void CWeapon::UpdateXForm()
{
	const bool was_back = m_netcoop_back_mode;
	m_netcoop_back_mode = m_netcoop_back_valid = false;

	if (!H_Parent())
		return;

	// Get access to entity and its visual
	CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());

	if (!E)
	{
		return;
	}

	const CInventoryOwner* parent = smart_cast<const CInventoryOwner*>(E);
	if (!parent || parent->use_simplified_visual())
		return;

	if (parent->attached(this))
		return;

	IKinematics* V = smart_cast<IKinematics*>(E->Visual());
	VERIFY(V);

	// Get matrices
	int boneL = -1, boneR = -1, boneR2 = -1;

	// this ugly case is possible in case of a CustomMonster, not a Stalker, nor an Actor
	E->g_WeaponBones(boneL, boneR, boneR2);
	if (netcoop::enabled() && smart_cast<CActor*>(E)) m_strapped_mode = false;
	if (netcoop_back_carried())
	{
		m_netcoop_back_mode = true;
		m_netcoop_back_valid = netcoop_back_transform(XFORM());
		dwXF_Frame = Device.dwFrame;
		return;
	}
	if (Device.dwFrame == dwXF_Frame && !was_back) return;
	dwXF_Frame = Device.dwFrame;

	if (boneL < 0 || boneR < 0 || boneR2 < 0 || boneL >= V->LL_BoneCount() ||
		boneR >= V->LL_BoneCount() || boneR2 >= V->LL_BoneCount()) return;

	if ((HandDependence() == hd1Hand) || (GetState() == eReload) || (!E->g_Alive()))
		boneL = boneR2;

	V->CalculateBones_Invalidate();
	V->CalculateBones(TRUE);

	Fmatrix& mL = V->LL_GetTransform(u16(boneL));
	Fmatrix& mR = V->LL_GetTransform(u16(boneR));
	// Calculate
	Fmatrix mRes;
	Fvector R, D, N;
	D.sub(mL.c, mR.c);

	if (fis_zero(D.magnitude()))
	{
		// mR is in skeleton space; its translation cannot replace the
		// actor's world translation (the weapon would jump to the origin).
		mRes.mul_43(E->XFORM(), mR);
	}
	else
	{
		D.normalize();
		R.crossproduct(mR.j, D);
		if (fis_zero(R.magnitude()))
			R.crossproduct(mR.i, D);
		R.normalize();

		N.crossproduct(D, R);
		N.normalize();

		mRes.set(R, N, D, mR.c);
		mRes.mulA_43(E->XFORM());
	}

	UpdatePosition(mRes);
}

void CWeapon::UpdateFireDependencies_internal()
{
	if (Device.dwFrame != dwFP_Frame)
	{
		dwFP_Frame = Device.dwFrame;

		UpdateXForm();

		if (GetHUDmode())
		{
			HudItemData()->setup_firedeps(m_current_firedeps);
			VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
		}
		else
		{
			// 3rd person or no parent
			Fmatrix& parent = XFORM();
			Fvector& fp = vLoadedFirePoint;
			Fvector& fp2 = vLoadedFirePoint2;
			Fvector& sp = vLoadedShellPoint;
			Fvector& fps = vLoadedFirePointSilencer;

			parent.transform_tiny(m_current_firedeps.vLastFP, fp);
			parent.transform_tiny(m_current_firedeps.vLastFP2, fp2);
			parent.transform_tiny(m_current_firedeps.vLastSP, sp);
			parent.transform_tiny(m_current_firedeps.vLastFPSilencer, fps);

			m_current_firedeps.vLastFD.set(0.f, 0.f, 1.f);
			parent.transform_dir(m_current_firedeps.vLastFD);

			m_current_firedeps.m_FireParticlesXForm.set(parent);
			VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
		}
	}
}

void updateCurrentScope() {
	if (!g_pGameLevel) return;

	CInventoryOwner* pGameObject = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(0));
	if (pGameObject) {
		if (pGameObject->inventory().ActiveItem()) {
			CWeapon* weapon = smart_cast<CWeapon*>(pGameObject->inventory().ActiveItem());
			if (weapon) {
				weapon->UpdateZoomParams();
			}
		}
	}
}

void CWeapon::UpdateZoomParams() {
	//////////
	m_zoom_params.m_fMinBaseZoomFactor = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "min_scope_zoom_factor", 200.0f);


	float zoom_multiple = 1.0f;
	if (zoomFlags.test(SDS_ZOOM) && (SDS_Radius(m_zoomtype == 1) > 0.0)) {
		zoom_multiple = scope_scrollpower;
	}

	//////////

	// Load scopes.xml if it's not loaded
	if (pWpnScopeXml == nullptr)
	{
		pWpnScopeXml = new CUIXml();
		pWpnScopeXml->Load(CONFIG_PATH, UI_PATH, "scopes.xml");
	}

	// update zoom factor
	if (m_zoomtype == 2) //GL
	{
		m_zoom_params.m_bUseDynamicZoom = m_zoom_params.m_bUseDynamicZoom_GL || READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "scope_dynamic_zoom_gl", false);
		m_zoom_params.m_fScopeZoomFactor = g_player_hud->m_adjust_mode ? g_player_hud->m_adjust_zoom_factor[1] : READ_IF_EXISTS(pSettings, r_float, cNameSect(), "gl_zoom_factor", 0);
		m_zoom_params.m_fZoomStepCount = 0;
	} else if (m_zoomtype == 1) //Alt
	{
		m_zoom_params.m_bUseDynamicZoom = m_zoom_params.m_bUseDynamicZoom_Alt || READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "scope_dynamic_zoom_alt", false);
		m_zoom_params.m_fScopeZoomFactor = (g_player_hud->m_adjust_mode ? g_player_hud->m_adjust_zoom_factor[2] : READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_zoom_factor_alt", 0)) / (READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture_alt", NULL) && zoomFlags.test(SDS_ZOOM) && (SDS_Radius(true) > 0.0) ? zoom_multiple : 1);
		m_zoom_params.m_fZoomStepCount = 0;
	} else //Main Sight
	{
		m_zoom_params.m_bUseDynamicZoom = m_zoom_params.m_bUseDynamicZoom_Primary || READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "scope_dynamic_zoom", false);
		u32 stepCount = 0;
		if (g_player_hud->m_adjust_mode)
		{
			m_zoom_params.m_fScopeZoomFactor = g_player_hud->m_adjust_zoom_factor[0] / zoom_multiple;
		} else if (ALife::eAddonPermanent != m_eScopeStatus && 0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) && m_scopes.size())
		{
			m_zoom_params.m_fScopeZoomFactor = pSettings->r_float(GetScopeName(), "scope_zoom_factor") / zoom_multiple;
			if (m_modular_attachments) {
				m_zoom_params.m_bUseDynamicZoom = READ_IF_EXISTS(pSettings, r_bool, GetScopeName(), "scope_dynamic_zoom", false);
				m_zoom_params.m_fMinBaseZoomFactor = READ_IF_EXISTS(pSettings, r_float, GetScopeName(), "min_scope_zoom_factor", 200.0f);
				stepCount = READ_IF_EXISTS(pSettings, r_float, GetScopeName(), "zoom_step_count", 0);
			}
		} else
		{
			m_zoom_params.m_fScopeZoomFactor = m_zoom_params.m_fBaseZoomFactor / zoom_multiple;
		}
		if (stepCount == 0)
			stepCount = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "zoom_step_count", 0);
		m_zoom_params.m_fZoomStepCount = stepCount;
	}

	if (IsZoomed() && owns_view_effects(this)) {
		scope_radius = SDS_Radius(m_zoomtype == 1);
		if (m_zoomtype == 0 && zoomFlags.test(SDS_SPEED) && (scope_radius > 0.0)) {
			sens_multiple = scope_scrollpower;
		} else {
			sens_multiple = 1.0f;
		}


		if (m_zoom_params.m_bUseDynamicZoom) {
			SetZoomFactor(m_fRTZoomFactor / zoom_multiple);
		} else {
			SetZoomFactor(m_zoom_params.m_fScopeZoomFactor);
		}
	}
}

void CWeapon::UpdateUIScope()
{
	// Change or remove scope texture
	shared_str scope_tex_name;
	if (m_zoomtype == 0)
	{
		if (0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) && m_scopes.size())
		{
			if (!m_primary_scope_tex_name || m_modular_attachments) {
				m_primary_scope_tex_name = pSettings->r_string(GetScopeName(), "scope_texture");
			}
			scope_tex_name = m_primary_scope_tex_name;
		}
		else
		{
			if (!m_primary_scope_tex_name) {
				m_primary_scope_tex_name = READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture", NULL);
			}
			scope_tex_name = m_primary_scope_tex_name;

			// demonized: ugly hack to fix stuck scope texture on old scopes system
			if (!READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture", NULL)) {
				scope_tex_name = NULL;
			}
		}
	}
	else if (m_zoomtype == 1)
	{
		if (!m_secondary_scope_tex_name) {
			m_secondary_scope_tex_name = READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture_alt", NULL);
		}
		scope_tex_name = m_secondary_scope_tex_name;
	}

	if (!g_dedicated_server)
	{
		xr_delete(m_UIScope);
		if (owns_view_effects(this)) scope_2dtexactive = 0; //crookr

		if (!scope_tex_name || scope_tex_name.equal("none") || g_player_hud->m_adjust_mode) {
			//
		} else {
			m_scope_tex_name = scope_tex_name;
			m_UIScope = xr_new<CUIWindow>();
			CUIXmlInit::InitWindow(*pWpnScopeXml, scope_tex_name.c_str(), 0, m_UIScope);
		}		
	}
	UpdateZoomParams();
}

void CWeapon::SetUIScope(LPCSTR scope_texture)
{
	xr_delete(m_UIScope);
	if (owns_view_effects(this)) scope_2dtexactive = 0; //crookr

	m_scope_tex_name = scope_texture;
	m_UIScope = xr_new<CUIWindow>();
	CUIXmlInit::InitWindow(*pWpnScopeXml, scope_texture, 0, m_UIScope);
}

BOOL useSeparateUBGLKeybind = TRUE;
void CWeapon::SwitchZoomType()
{
	if (!useSeparateUBGLKeybind)
    {
		if (m_zoomtype == 0 && (m_altAimPos || g_player_hud->m_adjust_mode || (m_modular_attachments && IsScopeAttached() && READ_IF_EXISTS(pSettings, r_bool, GetScopeName(), "use_alt_aim_hud", false))))
		{
            SetZoomTypeAndParams(1);
		}
        else if (IsGrenadeLauncherAttached())
		{
            ToggleGrenadeLauncher();
            return;
		}
        else if (m_zoomtype != 0)
		{
            SetZoomTypeAndParams(0);
		}

		UpdateUIScope();
	}
    else
    {
		if (m_zoomtype == 0 && (m_altAimPos || g_player_hud->m_adjust_mode || (m_modular_attachments && IsScopeAttached() && READ_IF_EXISTS(pSettings, r_bool, GetScopeName(), "use_alt_aim_hud", false))))
		{
			SetZoomTypeAndParams(1);
		}
        else if (m_zoomtype != 0)
		{
			SetZoomTypeAndParams(0);
		}

		UpdateUIScope();
	}
}

void CWeapon::ToggleGrenadeLauncher()
{
	if (!isGrenadeLauncherActive)
	{
		zoomTypeBeforeLauncher = m_zoomtype;
	}

	if (IsGrenadeLauncherAttached())
	{
		isGrenadeLauncherActive = !isGrenadeLauncherActive;
		SwitchState(eSwitch);
		return;
	}
}

void CWeapon::SetZoomTypeAndParams(u8 zoomType)
{
	if (zoomType == 1)
	{
		SetZoomType(1);
		m_zoom_params.m_bUseDynamicZoom = m_zoom_params.m_bUseDynamicZoom_Alt || READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "scope_dynamic_zoom_alt", false);
	}

	if (zoomType == 0)
	{
		SetZoomType(0);
		m_zoom_params.m_bUseDynamicZoom = m_zoom_params.m_bUseDynamicZoom_Primary || READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "scope_dynamic_zoom", false);
	}
}

void CWeapon::SetZoomType(u8 new_zoom_type)
{
    int previous_zoom_type = m_zoomtype;
    m_zoomtype = new_zoom_type;

    ::luabind::functor<void> funct;
    if (ai().script_engine().functor("_G.CWeapon_OnSwitchZoomType", funct))
    {
        funct(this->lua_game_object(), previous_zoom_type, m_zoomtype);
    }
}

extern float g_ironsights_factor;

// new easing for hud_fov_aim_factor
inline float easeInQuart(float x)
{
	return x * x * x * x;
}

// new easing for hud_fov_aim_factor
inline float easeOutQuart(float x)
{
	return 1 - pow(1 - x, 4);
}

float CWeapon::GetTargetHudFov()
{
	float base = inherited::GetTargetHudFov();

	// check aim state to determine easing
	float x = IsZoomed() ? easeOutQuart(m_zoom_params.m_fZoomRotationFactor) : easeInQuart(m_zoom_params.m_fZoomRotationFactor);
	float factor = hud_fov_aim_factor > 0 ? hud_fov_aim_factor * hud_fov_aim_multiplier : 1; // ltx hud_fov_aim_factor
	base = (base * factor) * x + base * (1 - x);

	/*
	if (m_zoom_params.m_fBaseZoomFactor == 0.f)
	{
		base = _lerp(base, base * (g_ironsights_factor / 1.7f), m_zoom_params.m_fZoomRotationFactor);
		clamp(base, 0.1f, 1.f);
	}
	*/

	return base;
}

static float lerp(float a, float b, float t)
{
	return a * (1 - t) + b * t;
}

float CWeapon::GetTargetNearWallOffset()
{
	float ofs = inherited::GetTargetNearWallOffset();
	float ofs_ads = ofs;
	clamp(ofs_ads, ofs_ads, m_nearwall_zoomed_range);
	return lerp(ofs, ofs_ads, GetZRotatingFactor());
}

void CWeapon::ForceUpdateFireParticles()
{
	if (!GetHUDmode())
	{
		//update particlesXFORM real bullet direction
		if (!H_Parent()) return;

		Fvector p, d;
		smart_cast<CEntity*>(H_Parent())->g_fireParams(this, p, d);

		Fmatrix _pxf;
		_pxf.k = d;
		_pxf.i.crossproduct(Fvector().set(0.0f, 1.0f, 0.0f), _pxf.k);
		_pxf.j.crossproduct(_pxf.k, _pxf.i);
		_pxf.c = XFORM().c;

		m_current_firedeps.m_FireParticlesXForm.set(_pxf);
	}
}

void CWeapon::Load(LPCSTR section)
{
	inherited::Load(section);
	CShootingObject::Load(section);

	if (pSettings->line_exist(section, "flame_particles_2"))
		m_sFlameParticles2 = pSettings->r_string(section, "flame_particles_2");

	// load ammo classes
	m_ammoTypes.clear();
	LPCSTR S = pSettings->r_string(section, "ammo_class");
	if (S && S[0])
	{
		string128 _ammoItem;
		int count = _GetItemCount(S);
		for (int it = 0; it < count; ++it)
		{
			_GetItem(S, it, _ammoItem);
			m_ammoTypes.push_back(_ammoItem);
		}
	}

	iAmmoElapsed = pSettings->r_s32(section, "ammo_elapsed");
	iMagazineSize = pSettings->r_s32(section, "ammo_mag_size");

	////////////////////////////////////////////////////
	// дисперсия стрельбы

	//подбрасывание камеры во время отдачи
	u8 rm = READ_IF_EXISTS(pSettings, r_u8, section, "cam_return", 1);
	cam_recoil.ReturnMode = (rm == 1);

	rm = READ_IF_EXISTS(pSettings, r_u8, section, "cam_return_stop", 0);
	cam_recoil.StopReturn = (rm == 1);

	float temp_f = 0.0f;
	temp_f = pSettings->r_float(section, "cam_relax_speed");
	cam_recoil.RelaxSpeed = _abs(deg2rad(temp_f));
	//AVO: commented out as very minor and is clashing with weapon mods
	//UNDONE after non fatal VERIFY implementation
	VERIFY(!fis_zero(cam_recoil.RelaxSpeed));
	if (fis_zero(cam_recoil.RelaxSpeed))
	{
		cam_recoil.RelaxSpeed = EPS_L;
	}

	cam_recoil.RelaxSpeed_AI = cam_recoil.RelaxSpeed;
	if (pSettings->line_exist(section, "cam_relax_speed_ai"))
	{
		temp_f = pSettings->r_float(section, "cam_relax_speed_ai");
		cam_recoil.RelaxSpeed_AI = _abs(deg2rad(temp_f));
		VERIFY(!fis_zero(cam_recoil.RelaxSpeed_AI));
		if (fis_zero(cam_recoil.RelaxSpeed_AI))
		{
			cam_recoil.RelaxSpeed_AI = EPS_L;
		}
	}
	temp_f = pSettings->r_float(section, "cam_max_angle");
	cam_recoil.MaxAngleVert = _abs(deg2rad(temp_f));
	VERIFY(!fis_zero(cam_recoil.MaxAngleVert));
	if (fis_zero(cam_recoil.MaxAngleVert))
	{
		cam_recoil.MaxAngleVert = EPS;
	}

	temp_f = pSettings->r_float(section, "cam_max_angle_horz");
	cam_recoil.MaxAngleHorz = _abs(deg2rad(temp_f));
	VERIFY(!fis_zero(cam_recoil.MaxAngleHorz));
	if (fis_zero(cam_recoil.MaxAngleHorz))
	{
		cam_recoil.MaxAngleHorz = EPS;
	}

	temp_f = pSettings->r_float(section, "cam_step_angle_horz");
	cam_recoil.StepAngleHorz = deg2rad(temp_f);

	cam_recoil.DispersionFrac = _abs(READ_IF_EXISTS(pSettings, r_float, section, "cam_dispersion_frac", 0.7f));

	//ïîäáðàñûâàíèå êàìåðû âî âðåìÿ îòäà÷è â ðåæèìå zoom ==> ironsight or scope
	//zoom_cam_recoil.Clone( cam_recoil ); ==== íåëüçÿ !!!!!!!!!!
	zoom_cam_recoil.RelaxSpeed = cam_recoil.RelaxSpeed;
	zoom_cam_recoil.RelaxSpeed_AI = cam_recoil.RelaxSpeed_AI;
	zoom_cam_recoil.DispersionFrac = cam_recoil.DispersionFrac;
	zoom_cam_recoil.MaxAngleVert = cam_recoil.MaxAngleVert;
	zoom_cam_recoil.MaxAngleHorz = cam_recoil.MaxAngleHorz;
	zoom_cam_recoil.StepAngleHorz = cam_recoil.StepAngleHorz;

	zoom_cam_recoil.ReturnMode = cam_recoil.ReturnMode;
	zoom_cam_recoil.StopReturn = cam_recoil.StopReturn;

	if (pSettings->line_exist(section, "zoom_cam_relax_speed"))
	{
		zoom_cam_recoil.RelaxSpeed = _abs(deg2rad(pSettings->r_float(section, "zoom_cam_relax_speed")));
		VERIFY(!fis_zero(zoom_cam_recoil.RelaxSpeed));
		if (fis_zero(zoom_cam_recoil.RelaxSpeed))
		{
			zoom_cam_recoil.RelaxSpeed = EPS_L;
		}
	}
	if (pSettings->line_exist(section, "zoom_cam_relax_speed_ai"))
	{
		zoom_cam_recoil.RelaxSpeed_AI = _abs(deg2rad(pSettings->r_float(section, "zoom_cam_relax_speed_ai")));
		VERIFY(!fis_zero(zoom_cam_recoil.RelaxSpeed_AI));
		if (fis_zero(zoom_cam_recoil.RelaxSpeed_AI))
		{
			zoom_cam_recoil.RelaxSpeed_AI = EPS_L;
		}
	}
	if (pSettings->line_exist(section, "zoom_cam_max_angle"))
	{
		zoom_cam_recoil.MaxAngleVert = _abs(deg2rad(pSettings->r_float(section, "zoom_cam_max_angle")));
		VERIFY(!fis_zero(zoom_cam_recoil.MaxAngleVert));
		if (fis_zero(zoom_cam_recoil.MaxAngleVert))
		{
			zoom_cam_recoil.MaxAngleVert = EPS;
		}
	}
	if (pSettings->line_exist(section, "zoom_cam_max_angle_horz"))
	{
		zoom_cam_recoil.MaxAngleHorz = _abs(deg2rad(pSettings->r_float(section, "zoom_cam_max_angle_horz")));
		VERIFY(!fis_zero(zoom_cam_recoil.MaxAngleHorz));
		if (fis_zero(zoom_cam_recoil.MaxAngleHorz))
		{
			zoom_cam_recoil.MaxAngleHorz = EPS;
		}
	}
	if (pSettings->line_exist(section, "zoom_cam_step_angle_horz"))
	{
		zoom_cam_recoil.StepAngleHorz = deg2rad(pSettings->r_float(section, "zoom_cam_step_angle_horz"));
	}
	if (pSettings->line_exist(section, "zoom_cam_dispersion_frac"))
	{
		zoom_cam_recoil.DispersionFrac = _abs(pSettings->r_float(section, "zoom_cam_dispersion_frac"));
	}

	m_pdm.m_fPDM_disp_base = pSettings->r_float(section, "PDM_disp_base");
	m_pdm.m_fPDM_disp_vel_factor = pSettings->r_float(section, "PDM_disp_vel_factor");
	m_pdm.m_fPDM_disp_accel_factor = pSettings->r_float(section, "PDM_disp_accel_factor");
	m_pdm.m_fPDM_disp_crouch = pSettings->r_float(section, "PDM_disp_crouch");
	m_pdm.m_fPDM_disp_crouch_no_acc = pSettings->r_float(section, "PDM_disp_crouch_no_acc");
	m_pdm.m_fPDM_disp_buckShot = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_buckshot", 1.f);
	m_crosshair_inertion = READ_IF_EXISTS(pSettings, r_float, section, "crosshair_inertion", 5.91f);
	m_first_bullet_controller.load(section);
	fireDispersionConditionFactor = pSettings->r_float(section, "fire_dispersion_condition_factor");

	// modified by Peacemaker [17.10.08]
	//	misfireProbability			  = pSettings->r_float(section,"misfire_probability");
	//	misfireConditionK			  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_condition_k",	1.0f);
	misfireStartCondition = pSettings->r_float(section, "misfire_start_condition");
	misfireEndCondition = READ_IF_EXISTS(pSettings, r_float, section, "misfire_end_condition", 0.f);
	misfireStartProbability = READ_IF_EXISTS(pSettings, r_float, section, "misfire_start_prob", 0.f);
	misfireEndProbability = pSettings->r_float(section, "misfire_end_prob");
	conditionDecreasePerShot = pSettings->r_float(section, "condition_shot_dec");
	conditionDecreasePerQueueShot = READ_IF_EXISTS(pSettings, r_float, section, "condition_queue_shot_dec",
	                                               conditionDecreasePerShot);

	vLoadedFirePoint = pSettings->r_fvector3(section, "fire_point");

	if (pSettings->line_exist(section, "fire_point2"))
		vLoadedFirePoint2 = pSettings->r_fvector3(section, "fire_point2");
	else
		vLoadedFirePoint2 = vLoadedFirePoint;

	if (pSettings->line_exist(section, "fire_point_silencer"))
		vLoadedFirePointSilencer = pSettings->r_fvector3(section, "fire_point_silencer");
	else
		vLoadedFirePointSilencer = vLoadedFirePoint;

	// hands
	eHandDependence = EHandDependence(pSettings->r_s32(section, "hand_dependence"));
	m_bIsSingleHanded = true;
	if (pSettings->line_exist(section, "single_handed"))
		m_bIsSingleHanded = !!pSettings->r_bool(section, "single_handed");
	//
	m_fMinRadius = pSettings->r_float(section, "min_radius");
	m_fMaxRadius = pSettings->r_float(section, "max_radius");

	// èíôîðìàöèÿ î âîçìîæíûõ àïãðåéäàõ è èõ âèçóàëèçàöèè â èíâåíòàðå
	m_eScopeStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "scope_status");
	m_eSilencerStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "silencer_status");
	m_eGrenadeLauncherStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "grenade_launcher_status");

	m_altAimPos = READ_IF_EXISTS(pSettings, r_bool, section, "use_alt_aim_hud", false);

	m_zoom_params.m_bZoomEnabled = !!pSettings->r_bool(section, "zoom_enabled");
	m_zoom_params.m_fZoomRotateTime = pSettings->r_float(section, "zoom_rotate_time");
	m_fZoomRotateModifier = READ_IF_EXISTS(pSettings, r_float, section, "zoom_rotate_modifier", 1);
	m_zoom_params.m_fBaseZoomFactor = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_zoom_factor", 0);
	m_modular_attachments = READ_IF_EXISTS(pSettings, r_bool, section, "modular_attachments", false);

	if (m_eScopeStatus == ALife::eAddonAttachable)
	{
		if (m_modular_attachments)
		{
			LPCSTR scope_group = pSettings->r_string(section, "modular_scope_group");
			LPCSTR scopes = pSettings->r_string(scope_group, "scopes");

			for (int i = 0, count = _GetItemCount(scopes); i < count; ++i)
			{
				string128 scope;
				_GetItem(scopes, i, scope);
				m_scopes.push_back(scope);
			}
		}
		else if (pSettings->line_exist(section, "scopes_sect"))
		{
			LPCSTR str = pSettings->r_string(section, "scopes_sect");
			for (int i = 0, count = _GetItemCount(str); i < count; ++i)
			{
				string128 scope_section;
				_GetItem(str, i, scope_section);
				m_scopes.push_back(scope_section);
			}
		}
		else
		{
			m_scopes.push_back(section);
		}
	}
	else if (m_eScopeStatus == ALife::eAddonPermanent)
	{
		shared_str scope_tex_name = READ_IF_EXISTS(pSettings, r_string, cNameSect(), "scope_texture", NULL);

		if (!!scope_tex_name && !scope_tex_name.equal("none") && !g_player_hud->m_adjust_mode)
		{
			if (!g_dedicated_server)
			{
				m_UIScope = xr_new<CUIWindow>();
				if (!pWpnScopeXml)
				{
					pWpnScopeXml = xr_new<CUIXml>();
					pWpnScopeXml->Load(CONFIG_PATH, UI_PATH, "scopes.xml");
				}
				m_scope_tex_name = scope_tex_name;
				CUIXmlInit::InitWindow(*pWpnScopeXml, scope_tex_name.c_str(), 0, m_UIScope);
			}
		}
	}

	if (m_eSilencerStatus == ALife::eAddonAttachable)
	{
		m_sSilencerName = pSettings->r_string(section, "silencer_name");
		m_iSilencerX = pSettings->r_s32(section, "silencer_x");
		m_iSilencerY = pSettings->r_s32(section, "silencer_y");
	}

	if (m_eGrenadeLauncherStatus == ALife::eAddonAttachable)
	{
		m_sGrenadeLauncherName = pSettings->r_string(section, "grenade_launcher_name");
		m_iGrenadeLauncherX = pSettings->r_s32(section, "grenade_launcher_x");
		m_iGrenadeLauncherY = pSettings->r_s32(section, "grenade_launcher_y");
	}

	InitAddons();

	if (pSettings->line_exist(section, "auto_spawn_ammo"))
		m_bAutoSpawnAmmo = pSettings->r_bool(section, "auto_spawn_ammo");
	else
		m_bAutoSpawnAmmo = TRUE;

	m_zoom_params.m_fSecondVPFovFactor = READ_IF_EXISTS(pSettings, r_float, section, "scope_lense_fov", 0.0f);
	m_zoom_params.m_bHideCrosshairInZoom = true;

	if (pSettings->line_exist(hud_sect, "zoom_hide_crosshair"))
		m_zoom_params.m_bHideCrosshairInZoom = !!pSettings->r_bool(hud_sect, "zoom_hide_crosshair");

	Fvector def_dof;
	def_dof.set(-1, -1, -1);
	m_zoom_params.m_ZoomDof = READ_IF_EXISTS(pSettings, r_fvector3, section, "zoom_dof", Fvector().set(-1, -1, -1));
	m_zoom_params.m_bZoomDofEnabled = !def_dof.similar(m_zoom_params.m_ZoomDof);

	m_zoom_params.m_ReloadDof = READ_IF_EXISTS(pSettings, r_fvector4, section, "reload_dof",
	                                           Fvector4().set(-1, -1, -1, -1));

	//Swartz: empty reload
	m_zoom_params.m_ReloadEmptyDof = READ_IF_EXISTS(pSettings, r_fvector4, section, "reload_empty_dof",
	                                                Fvector4().set(-1, -1, -1, -1));
	//-Swartz

	m_bHasTracers = !!READ_IF_EXISTS(pSettings, r_bool, section, "tracers", true);
	m_u8TracerColorID = READ_IF_EXISTS(pSettings, r_u8, section, "tracers_color_ID", u8(-1));

	// momopate
	m_bSilencedTracers = READ_IF_EXISTS(pSettings, r_bool, section, "silenced_tracers", false);

	string256 temp;
	for (int i = egdNovice; i < egdCount; ++i)
	{
		strconcat(sizeof(temp), temp, "hit_probability_", get_token_name(difficulty_type_token, i));
		m_hit_probability[i] = READ_IF_EXISTS(pSettings, r_float, section, temp, 1.f);
	}

	m_zoom_params.m_bUseDynamicZoom = READ_IF_EXISTS(pSettings, r_bool, section, "scope_dynamic_zoom", FALSE);
	m_zoom_params.m_sUseZoomPostprocess = 0;
	m_zoom_params.m_sUseBinocularVision = 0;

	// Added by Axel, to enable optional condition use on any item
	m_flags.set(FUsingCondition, READ_IF_EXISTS(pSettings, r_bool, section, "use_condition", TRUE));

	m_APk = READ_IF_EXISTS(pSettings, r_float, section, "ap_modifier", 1.0f);

	m_bCanBeLowered = READ_IF_EXISTS(pSettings, r_bool, section, "can_be_lowered", false);

	m_fSafeModeRotateTime = READ_IF_EXISTS(pSettings, r_float, section, "weapon_lower_speed", 1.f);
	hud_fov_aim_multiplier = READ_IF_EXISTS(pSettings, r_float, section, "hud_fov_aim_factor", 1.f);

	UpdateUIScope();

	// Rezy safemode blend anms
	m_safemode_anm[0].name = READ_IF_EXISTS(pSettings, r_string, *hud_sect, "safemode_anm", nullptr);
	m_safemode_anm[1].name = READ_IF_EXISTS(pSettings, r_string, *hud_sect, "safemode_anm2", nullptr);
	m_safemode_anm[0].speed = READ_IF_EXISTS(pSettings, r_float, *hud_sect, "safemode_anm_speed", 1.f);
	m_safemode_anm[1].speed = READ_IF_EXISTS(pSettings, r_float, *hud_sect, "safemode_anm_speed2", 1.f);
	m_safemode_anm[0].power = READ_IF_EXISTS(pSettings, r_float, *hud_sect, "safemode_anm_power", 1.f);
	m_safemode_anm[1].power = READ_IF_EXISTS(pSettings, r_float, *hud_sect, "safemode_anm_power2", 1.f);

	m_shoot_shake_mat.identity();

	m_playFullShotAnim = READ_IF_EXISTS(pSettings, r_bool, *hud_sect, "rpm_anim_fix", true);
	//--DSR-- SilencerOverheat_start
	if (m_eSilencerStatus == ALife::eAddonAttachable)
	{
		auto kinematics = smart_cast<IKinematics*>(renderable.visual);
		if (kinematics)
		{
			auto visual = kinematics->GetVisualByBone("wpn_silencer");
			if (visual)
				visual->MarkAsGlowing(true);
		}
	}
	//--DSR-- SilencerOverheat_end

	m_nearwall_zoomed_range = READ_IF_EXISTS(pSettings, r_float, section, "nearwall_zoomed_range", 0.04f);

	m_firepos = READ_IF_EXISTS(pSettings, r_bool, section, "firepos", true);
	m_aimpos = READ_IF_EXISTS(pSettings, r_bool, section, "aimpos", true);
}

// demonized: World model on stalkers adjustments
void CWeapon::set_mFirePoint(Fvector &fire_point) {
	vLoadedFirePoint = fire_point;
}

void CWeapon::set_mFirePoint2(Fvector &fire_point) {
	vLoadedFirePoint2 = fire_point;
}

void CWeapon::set_mShellPoint(Fvector &fire_point) {
	vLoadedShellPoint = fire_point;
}

void CWeapon::LoadFireParams(LPCSTR section)
{
	cam_recoil.Dispersion = deg2rad(pSettings->r_float(section, "cam_dispersion"));
	cam_recoil.DispersionInc = 0.0f;

	if (pSettings->line_exist(section, "cam_dispersion_inc"))
	{
		cam_recoil.DispersionInc = deg2rad(pSettings->r_float(section, "cam_dispersion_inc"));
	}

	zoom_cam_recoil.Dispersion = cam_recoil.Dispersion;
	zoom_cam_recoil.DispersionInc = cam_recoil.DispersionInc;

	if (pSettings->line_exist(section, "zoom_cam_dispersion"))
	{
		zoom_cam_recoil.Dispersion = deg2rad(pSettings->r_float(section, "zoom_cam_dispersion"));
	}
	if (pSettings->line_exist(section, "zoom_cam_dispersion_inc"))
	{
		zoom_cam_recoil.DispersionInc = deg2rad(pSettings->r_float(section, "zoom_cam_dispersion_inc"));
	}

	CShootingObject::LoadFireParams(section);
};

void GetZoomData(const float scope_factor, const float zoom_step_count, const float min_zoom_setting, float& delta, float& min_zoom_factor);
void newGetZoomDelta(const float scope_factor, float& delta, const float min_zoom_factor, float steps);
extern BOOL useNewZoomDeltaAlgorithm;

void NewGetZoomData(const float scope_factor, const float zoom_step_count, float& delta, float& min_zoom_factor, float zoom, float min_zoom)
{
	float def_fov = float(g_fov);
	float delta_factor_total = def_fov - scope_factor;
	VERIFY(delta_factor_total > 0);
	float loc_min_zoom_factor = ((atan(tan(def_fov * (0.5 * PI / 180)) / g_ironsights_factor) / (0.5 * PI / 180)) / 0.75f) * (scope_radius > 0.0 ? scope_scrollpower : 1);

	if (min_zoom < loc_min_zoom_factor) {
		min_zoom_factor = min_zoom;
	} else {
		min_zoom_factor = loc_min_zoom_factor;
	}

	float steps = zoom_step_count ? zoom_step_count : n_zoom_step_count;
	delta = (min_zoom_factor - scope_factor) / steps;

	if (useNewZoomDeltaAlgorithm)
		newGetZoomDelta(scope_factor, delta, min_zoom_factor, steps);

	//Msg("min zoom factor %f, min zoom %f, loc min zoom factor %f, g_ironsights_factor %f, scope_radius %f, scope_scrollpower %f, zoom_step_count %f, n_zoom_step_count %f, steps %f, delta %f", min_zoom_factor, min_zoom, loc_min_zoom_factor, g_ironsights_factor, scope_radius, scope_scrollpower, zoom_step_count, n_zoom_step_count, steps, delta);
}

BOOL CWeapon::net_Spawn(CSE_Abstract* DC)
{
	if (m_zoom_params.m_bUseDynamicZoom)
	{
		float delta, min_zoom_factor;
		float power = scope_radius > 0.0 ? scope_scrollpower : 1;
		if (zoomFlags.test(NEW_ZOOM)) {
			NewGetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, delta, min_zoom_factor, GetZoomFactor() * power, m_zoom_params.m_fMinBaseZoomFactor);
		} else {
			GetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, m_zoom_params.m_fMinBaseZoomFactor, delta, min_zoom_factor);
		}
		m_fRTZoomFactor = min_zoom_factor;
	}
	else
		m_fRTZoomFactor = m_zoom_params.m_fScopeZoomFactor;

	BOOL bResult = inherited::net_Spawn(DC);
	CSE_Abstract* e = (CSE_Abstract*)(DC);
	CSE_ALifeItemWeapon* E = smart_cast<CSE_ALifeItemWeapon*>(e);
	
	iAmmoElapsed = E->a_elapsed;
	m_flagsAddOnState = E->m_addon_flags.get();
	
	if (m_modular_attachments && m_cur_scope == 0 && (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) != 0 && m_scopes.size() > 1)
	{
		m_cur_scope = ::Random.randI(1, m_scopes.size());
		CWeaponMagazined* wm = smart_cast<CWeaponMagazined*>(this);
		if (wm)
		{
			wm->LoadScopeKoeffs();
			m_scopeItem = xr_new<CAnonHudItem>();
			m_scopeItem->Load(m_scopes[m_cur_scope].c_str());
		}
	}

	m_ammoType = E->ammo_type;
	SetState(E->wpn_state);
	SetNextState(E->wpn_state);

    if (!m_ammoTypes[m_ammoType].c_str())
    {
        Msg("![%s] ERROR: CWeapon::net_Spawn: m_ammoTypes[m_ammoType] is invalid, m_ammoTypes.size %d, m_ammoType %d", Name(), m_ammoTypes.size(), m_ammoType);
        m_ammoType = 0;
    }

	m_DefaultCartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType, m_APk);
	if (iAmmoElapsed)
	{
		m_fCurrentCartirdgeDisp = m_DefaultCartridge.param_s.kDisp;
		for (int i = 0; i < iAmmoElapsed; ++i)
			m_magazine.push_back(m_DefaultCartridge);
	}

	UpdateAddonsVisibility();
	InitAddons();

	VERIFY((u32) iAmmoElapsed == m_magazine.size());
	m_bAmmoWasSpawned = false;

	return bResult;
}

void CWeapon::net_Destroy()
{
	inherited::net_Destroy();

	//óäàëèòü îáúåêòû ïàðòèêëîâ
	StopFlameParticles();
	StopFlameParticles2();
	StopLight();
	Light_Destroy();

	while (m_magazine.size()) m_magazine.pop_back();
}

BOOL CWeapon::IsUpdating()
{
	bool bIsActiveItem = m_pInventory && m_pInventory->ActiveItem() == this;
	return bIsActiveItem || bWorking; // || IsPending() || getVisible();
}

void CWeapon::net_Export(NET_Packet& P)
{
	inherited::net_Export(P);

	P.w_float_q8(GetCondition(), 0.0f, 1.0f);

	u8 need_upd = IsUpdating() ? 1 : 0;
	P.w_u8(need_upd);
	P.w_u16(u16(iAmmoElapsed));
	P.w_u8(m_flagsAddOnState);
	P.w_u8(m_ammoType);
	P.w_u8((u8)GetState());
	P.w_u8((u8)IsZoomed());
}

void CWeapon::net_Import(NET_Packet& P)
{
	inherited::net_Import(P);

	float _cond;
	P.r_float_q8(_cond, 0.0f, 1.0f);
	SetCondition(_cond);

	u8 flags = 0;
	P.r_u8(flags);

	u16 ammo_elapsed = 0;
	P.r_u16(ammo_elapsed);

	u8 NewAddonState;
	P.r_u8(NewAddonState);

	m_flagsAddOnState = NewAddonState;
	UpdateAddonsVisibility();

	u8 ammoType, wstate;
	P.r_u8(ammoType);
	P.r_u8(wstate);

	u8 Zoom;
	P.r_u8((u8)Zoom);

	if (H_Parent() && H_Parent()->Remote())
	{
		if (Zoom) OnZoomIn();
		else OnZoomOut();
	};
	switch (wstate)
	{
	case eFire:
	case eFire2:
	case eSwitch:
	case eReload:
		{
		}
		break;
	default:
		{
		if (ammoType >= m_ammoTypes.size())
				Msg("!! Weapon [%d], State - [%d]", ID(), wstate);
			else
			{
				// Netcoop: the owner's client counts its own ammo; the server's
				// count arrives late and made rounds come back or vanish.
				if (!netcoop::client_owns_hud_item(&CHudItem::object()))
				{
					m_ammoType = ammoType;
					SetAmmoElapsed((ammo_elapsed));
				}
			}
		}
		break;
	}

	VERIFY((u32) iAmmoElapsed == m_magazine.size());
}

void CWeapon::save(NET_Packet& output_packet)
{
	inherited::save(output_packet);
	save_data(iAmmoElapsed, output_packet);
	save_data(m_cur_scope, output_packet);
	save_data(m_flagsAddOnState, output_packet);
	save_data(m_ammoType, output_packet);
	save_data(m_zoom_params.m_bIsZoomModeNow, output_packet);
	save_data(m_bRememberActorNVisnStatus, output_packet);
}

void CWeapon::load(IReader& input_packet)
{
	inherited::load(input_packet);
	load_data(iAmmoElapsed, input_packet);
	load_data(m_cur_scope, input_packet);
	load_data(m_flagsAddOnState, input_packet);
	UpdateAddonsVisibility();
	load_data(m_ammoType, input_packet);
	load_data(m_zoom_params.m_bIsZoomModeNow, input_packet);

	if (m_zoom_params.m_bIsZoomModeNow)
		OnZoomIn();
	else
		OnZoomOut();

	load_data(m_bRememberActorNVisnStatus, input_packet);
}

bool CWeapon::netcoop_aim(Fvector& pos, Fvector& dir) const
{
	if (!m_netcoop_aim_time || Device.dwTimeGlobal - m_netcoop_aim_time > 1000)
		return false;
	pos.set(m_netcoop_aim_pos);
	dir.set(m_netcoop_aim_dir);
	return true;
}

bool CWeapon::netcoop_player_copy()
{
	if (!netcoop::enabled() || !H_Parent() || !smart_cast<CActor*>(H_Parent()))
		return false;
	if (netcoop::pure_client())
		return !netcoop::client_owns_hud_item(&CHudItem::object());
	return netcoop::server_player_copy(H_Parent());
}

// Netcoop server: no faster than the weapon fires. The fastest of the
// weapon's own intervals (single and mode/burst), with room for upgrades and
// scripted rate bonuses (x1.5), and a budget of three so shots bunched in one
// network packet are not lost. A client sending shots faster (a forged
// fire rate) gets them dropped; the fixed 30 ms before let any weapon fire
// 2000 rounds a minute.
bool CWeapon::netcoop_shot_allowed()
{
	if (CActor* actor = smart_cast<CActor*>(H_Parent()))
		if (actor->netcoop_seated()) return false;
	float interval = fOneShotTime;
	if (fModeShotTime > EPS && fModeShotTime < interval) interval = fModeShotTime;
	const float min_ms = _max(smart_cast<CWeaponKnife*>(this) ? 250.f : 30.f, interval * 1000.f / 1.5f);
	const u32 now = Device.dwTimeGlobal;
	m_netcoop_shot_budget = _min(3.f, m_netcoop_shot_budget + float(now - m_netcoop_budget_time) / min_ms);
	m_netcoop_budget_time = now;
	if (m_netcoop_shot_budget < 1.f)
	{
		static u32 logged = 0;
		if (now - logged > 5000) { logged = now; Msg("! [NetAnomaly][wpn] %s: shot faster than the weapon fires, dropped", cNameSect().c_str()); }
		return false;
	}
	m_netcoop_shot_budget -= 1.f;
	return true;
}

void CWeapon::OnEvent(NET_Packet& P, u16 type)
{
	switch (type)
	{
	case GE_NETCOOP_WPN_AIM:
		{
			if (P.r_elapsed() < 6 * sizeof(float)) break;
			Fvector pos, dir;
			P.r_vec3(pos);
			P.r_vec3(dir);
			if (P.r_elapsed() > 1) break;
			const u8 raw_kind = P.r_elapsed() ? P.r_u8() : 0;
			const bool zoomed = (raw_kind & 0x80) != 0;
			const u8 kind = raw_kind & 0x7f;
			// The server accepts a shot origin near the holder only.
			if (OnServer() && H_Parent() && _valid(pos) && _valid(dir) && dir.square_magnitude() > EPS &&
				pos.distance_to(H_Parent()->Position()) < 3.f)
			{
				m_netcoop_aim_pos.set(pos);
				m_netcoop_aim_dir.set(dir).normalize();
				m_netcoop_aim_time = Device.dwTimeGlobal;
				// Netcoop server: exactly one shot per shot of the owner, along
				// the owner's aim (the copy's own firing loop is off: it did
				// not know the owner's fire mode and never stopped in time).
				const bool melee = smart_cast<CWeaponKnife*>(this) != nullptr;
				if (netcoop::server_player_copy(H_Parent()) &&
					(melee ? kind <= 1 : (iAmmoElapsed > 0 && !m_magazine.empty())) &&
					netcoop_shot_allowed())
				{
					m_netcoop_last_shot = Device.dwTimeGlobal;
					CActor* shot_actor = smart_cast<CActor*>(H_Parent());
					netcoop::ServerVictimScope shot_actor_scope(shot_actor);
					const bool prev_actor_zoom = shot_actor ? shot_actor->IsZoomAimingMode() : false;
					const bool prev_wpn_zoom = m_zoom_params.m_bIsZoomModeNow;
					const float prev_zoom_rot = m_zoom_params.m_fZoomRotationFactor;
					if (shot_actor) shot_actor->SetZoomAimingMode(zoomed);
					m_zoom_params.m_bIsZoomModeNow = zoomed;
					m_zoom_params.m_fZoomRotationFactor = zoomed ? 1.f : 0.f;
					// FireTrace creates bullets but does not run the ordinary shot
					// sound/weapon-fired callbacks. NPC hearing and GAMMA's shot
					// visibility stimulus need them on the authority as well.
					netcoop_fire_shot(kind, m_netcoop_aim_pos, m_netcoop_aim_dir);
					if (shot_actor) shot_actor->SetZoomAimingMode(prev_actor_zoom);
					m_zoom_params.m_bIsZoomModeNow = prev_wpn_zoom;
					m_zoom_params.m_fZoomRotationFactor = prev_zoom_rot;
				}
			}
			// Other clients: the owner fired once - its sound, flash and smoke.
			else if (netcoop::pure_client() && H_Parent() && smart_cast<CActor*>(H_Parent()) &&
				!netcoop::client_owns_hud_item(&CHudItem::object()))
				netcoop_shot_effect(kind);
		}
		break;
	case GE_ADDON_CHANGE:
		{
			P.r_u8(m_flagsAddOnState);
			InitAddons();
			UpdateAddonsVisibility();
		}
		break;

	case GE_WPN_STATE_CHANGE:
		{
			u8 state;
			P.r_u8(state);
			P.r_u8(m_sub_state);
			//			u8 NewAmmoType =
			P.r_u8();
			u8 AmmoElapsed = P.r_u8();
			u8 NextAmmo = P.r_u8();
			if (NextAmmo == undefined_ammo_type)
				m_set_next_ammoType_on_reload = undefined_ammo_type;
			else
				m_set_next_ammoType_on_reload = NextAmmo;

			// The owning netcoop client keeps its own weapon state and ammo.
			if (netcoop::client_owns_hud_item(&CHudItem::object()))
				break;
			// A netcoop server takes the ammo count of a player's weapon from
			// its owner, which reloads on its own client.
			if (OnClient() || (netcoop::enabled() && smart_cast<CActor*>(H_Parent())))
				SetAmmoElapsed(int(AmmoElapsed));
			OnStateSwitch(u32(state), GetState());
			// Netcoop server: a player's weapon is switched to firing by this
			// event, but magazine weapons shoot only while 'working', which
			// the trigger (FireStart) sets on the owner's client. Without it
			// the server copy never fired a bullet and player damage was 0.
			// Copies of a player's weapon (server, other clients) never run
			// their own firing loop: shots come one by one (GE_NETCOOP_WPN_AIM).
			if (netcoop_player_copy() && IsWorking())
				FireEnd();
			// Netcoop diagnostics (player damage, reload seen by others):
			// what a copy of a player's weapon does with the owner's state.
			if (netcoop::enabled() && H_Parent() && smart_cast<CActor*>(H_Parent()))
			{
				static u32 window = 0, count = 0;
				if (Device.dwTimeGlobal - window > 1000)
				{
					window = Device.dwTimeGlobal;
					count = 0;
				}
				if (++count <= 10)
					Msg("[Lost Zone][wpn] %s %s %s: event state %u sub %u, now state %u, ammo %u, working %d, valid %d, player copy %d, local %d",
					    OnServer() ? "server" : "client", H_Parent()->cName().c_str(), cNameSect().c_str(),
					    u32(state), u32(m_sub_state), GetState(), u32(AmmoElapsed), IsWorking() ? 1 : 0, IsValid() ? 1 : 0,
					    netcoop::server_player_copy(H_Parent()) ? 1 : 0, H_Parent()->Local() ? 1 : 0);
			}
		}
		break;
	default:
		{
			inherited::OnEvent(P, type);
		}
		break;
	}
};

void CWeapon::shedule_Update(u32 dT)
{
	// Queue shrink
	//	u32	dwTimeCL		= Level().timeServer()-NET_Latency;
	//	while ((NET.size()>2) && (NET[1].dwTimeStamp<dwTimeCL)) NET.pop_front();

	// Inherited
	inherited::shedule_Update(dT);
	//--DSR-- SilencerOverheat_start
	temperature -= (float)dT / 1000.f * sil_glow_cool_temp_rate;
	if (temperature < 0.f)
		temperature = 0.f;
	//--DSR-- SilencerOverheat_end
}

void CWeapon::OnH_B_Independent(bool just_before_destroy)
{
	RemoveShotEffector();

	inherited::OnH_B_Independent(just_before_destroy);

	FireEnd();
	SetPending(FALSE);
	SwitchState(eHidden);

	m_strapped_mode = false;
	m_zoom_params.m_bIsZoomModeNow = false;
	UpdateXForm();

	if (ParentIsActor())
		if (CActor* actor = Actor())
			actor->set_safemode(false);
}

void CWeapon::OnH_A_Independent()
{
	m_fLR_ShootingFactor = 0.f;
	m_fUD_ShootingFactor = 0.f;
	m_fBACKW_ShootingFactor = 0.f;
	inherited::OnH_A_Independent();
	Light_Destroy();
	UpdateAddonsVisibility();
};

void CWeapon::OnH_A_Chield()
{
	inherited::OnH_A_Chield();
	UpdateAddonsVisibility();
};

void CWeapon::OnActiveItem()
{
	//. from Activate
	UpdateAddonsVisibility();
	m_BriefInfo_CalcFrame = 0;

	//. Show
	SwitchState(eShowing);
	//-

	inherited::OnActiveItem();
	//åñëè ìû çàíðóæàåìñÿ è îðóæèå áûëî â ðóêàõ
	//.	SetState					(eIdle);
	//.	SetNextState				(eIdle);
}

void CWeapon::OnHiddenItem()
{
	m_BriefInfo_CalcFrame = 0;

	SwitchState(eHiding);

	OnZoomOut();
	inherited::OnHiddenItem();

	m_set_next_ammoType_on_reload = undefined_ammo_type;
}

void CWeapon::SendHiddenItem()
{
	// The owning netcoop client hides its weapon itself (SwitchState reports it).
	if (netcoop::client_owns_hud_item(&CHudItem::object()))
	{
		if (!CHudItem::object().getDestroy() && m_pInventory)
		{
			SwitchState(eHiding);
			SetPending(TRUE);
		}
		return;
	}
	if (!CHudItem::object().getDestroy() && m_pInventory)
	{
		// !!! Just single entry for given state !!!
		NET_Packet P;
		CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
		P.w_u8(u8(eHiding));
		P.w_u8(u8(m_sub_state));
		P.w_u8(m_ammoType);
		P.w_u8(u8(iAmmoElapsed & 0xff));
		P.w_u8(m_set_next_ammoType_on_reload);
		CHudItem::object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
		SetPending(TRUE);
	}
}

bool CWeapon::NeedBlendAnm()
{
	if (GetState() == eIdle && Actor() && Actor()->is_safemode())
		return true;

	if (IsZoomed() && psDeviceFlags2.test(rsAimSway))
		return true;

	if (psDeviceFlags2.test(rsBlendMoveAnims))
		return true;
	
	return inherited::NeedBlendAnm();
}

void CWeapon::OnH_B_Chield()
{
	inherited::OnH_B_Chield();

	OnZoomOut();
	m_set_next_ammoType_on_reload = undefined_ammo_type;
}

extern u32 hud_adj_mode;

bool CWeapon::AllowBore()
{
	return !Actor() || !Actor()->is_safemode();
}

void CWeapon::UpdateCL()
{
	inherited::UpdateCL();
	UpdateHUDAddonsVisibility();
	//ïîäñâåòêà îò âûñòðåëà
	UpdateLight();
	// Stage 11: 3P laser dot and canted/alt-aim tilt on remote actors.
	netcoop_update_tp_laser();
	if (m_netcoop_base_offset_ready && netcoop::enabled() && smart_cast<CActor*>(H_Parent()))
	{
		const bool canted = m_netcoop_alt_aim || (H_Parent() == Level().CurrentEntity() && m_zoomtype == 1 && IsZoomed());
		if (canted)
		{
			Fmatrix roll;
			roll.rotateZ(0.73f);
			m_Offset.mul_43(m_netcoop_base_offset, roll);
		}
		else
		{
			m_Offset = m_netcoop_base_offset;
		}
	}

	//íàðèñîâàòü ïàðòèêëû
	UpdateFlameParticles();
	UpdateFlameParticles2();

	if ((GetNextState() == GetState()) && H_Parent() == Level().CurrentEntity())
	{
		CActor* pActor = smart_cast<CActor*>(H_Parent());
		if (pActor && !pActor->AnyMove() && this == pActor->inventory().ActiveItem())
		{
			if (hud_adj_mode == 0 &&
				g_player_hud->script_anim_part == u8(-1) &&
				GetState() == eIdle &&
				(Device.dwTimeGlobal - m_dw_curr_substate_time > 20000) &&
				!IsZoomed() &&
				g_player_hud->attached_item(1) == NULL)
			{
				if (AllowBore())
					SwitchState(eBore);

				ResetSubStateTime();
			}
		}
	}

	if (m_zoom_params.m_pNight_vision && !need_renderable())
	{
		if (!m_zoom_params.m_pNight_vision->IsActive())
		{
			CActor* pA = smart_cast<CActor *>(H_Parent());
			R_ASSERT(pA);
			if (pA->GetNightVisionStatus())
			{
				m_bRememberActorNVisnStatus = pA->GetNightVisionStatus();
				pA->SwitchNightVision(false, false, false);
			}
			m_zoom_params.m_pNight_vision->Start(m_zoom_params.m_sUseZoomPostprocess, pA, false);
		}
	}
	else if (m_bRememberActorNVisnStatus)
	{
		m_bRememberActorNVisnStatus = false;
		EnableActorNVisnAfterZoom();
	}

	if (m_zoom_params.m_pVision)
		m_zoom_params.m_pVision->Update();
}

void CWeapon::EnableActorNVisnAfterZoom()
{
	CActor* pA = smart_cast<CActor *>(H_Parent());
	if (!pA)
		pA = g_actor;

	if (pA)
	{
		pA->SwitchNightVision(true, false, false);
		pA->GetNightVision()->PlaySounds(CNightVisionEffector::eIdleSound);
	}
}

bool CWeapon::need_renderable()
{
	return !Device.m_SecondViewport.IsSVPFrame() && !(IsZoomed() && ZoomTexture() && !IsRotatingToZoom());
}

void CWeapon::renderable_Render()
{
	UpdateXForm();
	if (m_netcoop_back_mode)
	{
		// Back-weapon rendering temporarily disabled.
		return;
	}

	//íàðèñîâàòü ïîäñâåòêó
	RenderLight();

	//åñëè ìû â ðåæèìå ñíàéïåðêè, òî ñàì HUD ðèñîâàòü íå íàäî
	if (IsZoomed() && !IsRotatingToZoom() && ZoomTexture())
		RenderHud(FALSE);
	else
		RenderHud(TRUE);

	inherited::renderable_Render();
}

void CWeapon::signal_HideComplete()
{
	m_fLR_ShootingFactor = 0.f;
	m_fUD_ShootingFactor = 0.f;
	m_fBACKW_ShootingFactor = 0.f;
	if (H_Parent())
		setVisible(FALSE);
	if (m_netcoop_laser_dot) m_netcoop_laser_dot.destroy();
	SetPending(FALSE);
}

void CWeapon::SetDefaults()
{
	SetPending(FALSE);

	m_flags.set(FUsingCondition, TRUE);
	bMisfire = false;
	m_flagsAddOnState = 0;
	m_zoom_params.m_bIsZoomModeNow = false;
}

void CWeapon::netcoop_load_prone_attachment(LPCSTR section)
{
	m_netcoop_prone_offset_valid=false;
	const LPCSTR prone_keys[]={"netcoop_prone_right","netcoop_prone_up","netcoop_prone_forward","netcoop_prone_position"};
	bool complete=true;
	for(LPCSTR key:prone_keys) if(!pSettings->line_exist(section,key)) complete=false;
	if(complete) {
		m_netcoop_prone_offset.identity();
		m_netcoop_prone_offset.i=pSettings->r_fvector3(section,prone_keys[0]);
		m_netcoop_prone_offset.j=pSettings->r_fvector3(section,prone_keys[1]);
		m_netcoop_prone_offset.k=pSettings->r_fvector3(section,prone_keys[2]);
		m_netcoop_prone_offset.c=pSettings->r_fvector3(section,prone_keys[3]);
		const auto& m=m_netcoop_prone_offset;
		m_netcoop_prone_offset_valid=_valid(m) && _abs(DET(m)-1.f)<.002f && m.c.magnitude()<1.f &&
			_abs(m.i.square_magnitude()-1.f)<.002f && _abs(m.j.square_magnitude()-1.f)<.002f &&
			_abs(m.k.square_magnitude()-1.f)<.002f && _abs(m.i.dotproduct(m.j))<.002f &&
			_abs(m.i.dotproduct(m.k))<.002f && _abs(m.j.dotproduct(m.k))<.002f;
		if(!m_netcoop_prone_offset_valid) Msg("! [diag][weapon] rejected invalid prone attachment for %s",section);
	}

}

bool CWeapon::netcoop_prone_attachment_active() const
{
	const CActor* actor=netcoop::pure_client() ? smart_cast<const CActor*>(H_Parent()):nullptr;
	return m_netcoop_prone_offset_valid && actor && actor->g_Alive() &&
		actor->netcoop_authored_launcher_pose() &&
		!actor->netcoop_seated() && !m_strapped_mode;
}

void CWeapon::UpdatePosition(const Fmatrix& trans)
{
	Position().set(trans.c);
	XFORM().mul(trans, netcoop_prone_attachment_active() ? m_netcoop_prone_offset : m_strapped_mode ? m_StrapOffset : m_Offset);
	VERIFY(!fis_zero(DET(renderable.xform)));
}

BOOL interruptFireOnAimToggle = FALSE;
bool CWeapon::Action(u16 cmd, u32 flags)
{
	if (inherited::Action(cmd, flags)) return true;

	CActor* pActor = smart_cast<CActor*>(H_Parent());

	switch (cmd)
	{
	case kWPN_FIRE:
		if (IsPending())
			return false;

		if (flags & CMD_START)
		{
			// Forbid shooting inside Bar (100 Rads) and Duty base safe territory on l05_bar.
			if (pActor && netcoop::enabled() && g_pGameLevel && Level().name() == "l05_bar")
			{
				const Fvector& pos = pActor->Position();
				const float dx_bar = pos.x - 120.f, dz_bar = pos.z - 52.f;
				const float dx_duty = pos.x - 220.f, dz_duty = pos.z - 128.f;
				if (dx_bar * dx_bar + dz_bar * dz_bar <= 65.f * 65.f ||
					dx_duty * dx_duty + dz_duty * dz_duty <= 70.f * 70.f)
					return true;
			}
			if (pActor && pActor->is_safemode())
			{
				pActor->set_safemode(false);
				return true;
			}

			if (bMisfire)
			{
				OnEmptyClick();
				if (!m_current_motion_def || !m_playFullShotAnim)
					SwitchState(eIdle);
			}
			
			FireStart();
		}
		else
			FireEnd();
		return true;
	case kWPN_NEXT:
		{
			//Disabled for script usage
			//return SwitchAmmoType(flags);
			return true;
		}

	case kWPN_ZOOM:
		if (IsZoomEnabled())
		{
			if (psActorFlags.test(AF_AIM_TOGGLE))
			{
				if (flags & CMD_START)
				{
					if (!IsZoomed())
					{
						if (!IsPending())
						{
							if (pActor && pActor->is_safemode())
								pActor->set_safemode(false);

							if (GetState() != eAimStart && HudAnimationExist("anm_idle_aim_start"))
								SwitchState(eAimStart);
							else if (interruptFireOnAimToggle && GetState() != eIdle)
								SwitchState(eIdle);

							OnZoomIn();
						}
					}
					else
					{
						if (GetState() != eAimEnd && HudAnimationExist("anm_idle_aim_end"))
							SwitchState(eAimEnd);

						OnZoomOut();
					}
				}
			}
			else
			{
				if (flags & CMD_START)
				{
					if (!IsZoomed() && !IsPending())
					{
						if (pActor && pActor->is_safemode())
							pActor->set_safemode(false);

						if (GetState() != eAimStart && HudAnimationExist("anm_idle_aim_start"))
							SwitchState(eAimStart);
						else if (interruptFireOnAimToggle && GetState() != eIdle)
							SwitchState(eIdle);

						OnZoomIn();
					}
				}
				else if (IsZoomed())
				{
					if (GetState() != eAimEnd && HudAnimationExist("anm_idle_aim_end"))
						SwitchState(eAimEnd);
					OnZoomOut();
				}
			}
			return true;
		}
		else
			return false;

	case kWPN_ZOOM_INC:
	case kWPN_ZOOM_DEC:
		if (IsZoomEnabled() && IsZoomed() && (flags & CMD_START))
		{
			if (cmd == kWPN_ZOOM_INC) ZoomInc();
			else ZoomDec();
			return true;
		}
		else
			return false;
	case kWPN_FUNC:
		{
			if (flags & CMD_START && !IsPending())
			{
				if (pActor && pActor->is_safemode())
					pActor->set_safemode(false);

				SwitchZoomType();
			}
			return true;
		}
	case kSAFEMODE:
		{
			if (pActor && flags & CMD_START && !IsPending() && m_bCanBeLowered)
			{
				bool new_state = !pActor->is_safemode();
				pActor->set_safemode(new_state);
				SetPending(TRUE);

				if (!new_state && m_safemode_anm[1].name)
					PlayBlendAnm(m_safemode_anm[1].name, m_safemode_anm[1].speed, m_safemode_anm[1].power, false);
				else if (m_safemode_anm[0].name)
					PlayBlendAnm(m_safemode_anm[0].name, m_safemode_anm[0].speed, m_safemode_anm[0].power, false);
			}
			return true;
		}
	case kCUSTOM21:
		if (useSeparateUBGLKeybind && flags & CMD_START && !IsPending())
		{
			if (pActor && pActor->is_safemode())
				pActor->set_safemode(false);
			
			ToggleGrenadeLauncher();
		}
		return true;
	break;
	}
	return false;
}

bool CWeapon::SwitchAmmoType(u32 flags)
{
	if (IsPending() || OnClient())
		return false;

	if (!(flags & CMD_START))
		return false;

	u8 l_newType = m_ammoType;
	bool b1, b2;
	do
	{
		l_newType = u8((u32(l_newType + 1)) % m_ammoTypes.size());
		b1 = (l_newType != m_ammoType);
		b2 = unlimited_ammo() ? false : (!m_pInventory->GetAny(m_ammoTypes[l_newType].c_str()));
	}
	while (b1 && b2);

	if (l_newType != m_ammoType)
	{
		m_set_next_ammoType_on_reload = l_newType;
		if (OnServer())
		{
			Reload();
		}
	}
	return true;
}

void CWeapon::SpawnAmmo(u32 boxCurr, LPCSTR ammoSect, u32 ParentID)
{
	if (!m_ammoTypes.size()) return;
	if (OnClient()) return;
	m_bAmmoWasSpawned = true;

	int l_type = 0;
	l_type %= m_ammoTypes.size();

	if (!ammoSect) ammoSect = m_ammoTypes[l_type].c_str();

	++l_type;
	l_type %= m_ammoTypes.size();

	CSE_Abstract* D = F_entity_Create(ammoSect);

	{
		CSE_ALifeItemAmmo* l_pA = smart_cast<CSE_ALifeItemAmmo*>(D);
		R_ASSERT(l_pA);
		l_pA->m_boxSize = (u16)pSettings->r_s32(ammoSect, "box_size");
		D->s_name = ammoSect;
		D->set_name_replace("");
		//.		D->s_gameid					= u8(GameID());
		D->s_RP = 0xff;
		D->ID = 0xffff;
		if (ParentID == 0xffffffff)
			D->ID_Parent = (u16)H_Parent()->ID();
		else
			D->ID_Parent = (u16)ParentID;

		D->ID_Phantom = 0xffff;
		D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
		D->RespawnTime = 0;
		l_pA->m_tNodeID = g_dedicated_server ? u32(-1) : ai_location().level_vertex_id();

		if (boxCurr == 0xffffffff)
			boxCurr = l_pA->m_boxSize;

		while (boxCurr)
		{
			l_pA->a_elapsed = (u16)(boxCurr > l_pA->m_boxSize ? l_pA->m_boxSize : boxCurr);
			NET_Packet P;
			D->Spawn_Write(P, TRUE);
			Level().Send(P, net_flags(TRUE));

			if (boxCurr > l_pA->m_boxSize)
				boxCurr -= l_pA->m_boxSize;
			else
				boxCurr = 0;
		}
	}
	F_entity_Destroy(D);
}

int CWeapon::GetSuitableAmmoTotal(bool use_item_to_spawn) const
{
	if (const_cast<CWeapon*>(this)->unlimited_ammo())
		return 999;

	int ae_count = iAmmoElapsed;
	if (!m_pInventory)
	{
		return ae_count;
	}

	//÷òîá íå äåëàòü ëèøíèõ ïåðåñ÷åòîâ
	if (m_pInventory->ModifyFrame() <= m_BriefInfo_CalcFrame)
	{
		return ae_count + m_iAmmoCurrentTotal;
	}
	m_BriefInfo_CalcFrame = Device.dwFrame;

	m_iAmmoCurrentTotal = 0;
	for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i)
	{
		m_iAmmoCurrentTotal += GetAmmoCount_forType(m_ammoTypes[i]);

		if (!use_item_to_spawn)
		{
			continue;
		}
		if (!inventory_owner().item_to_spawn())
		{
			continue;
		}
		m_iAmmoCurrentTotal += inventory_owner().ammo_in_box_to_spawn();
	}
	return ae_count + m_iAmmoCurrentTotal;
}

int CWeapon::GetAmmoCount(u8 ammo_type) const
{
	VERIFY(m_pInventory);
	R_ASSERT(ammo_type < m_ammoTypes.size());

	return GetAmmoCount_forType(m_ammoTypes[ammo_type]);
}

int CWeapon::GetAmmoCount_forType(shared_str const& ammo_type) const
{
	int res = 0;

	TIItemContainer::iterator itb = m_pInventory->m_belt.begin();
	TIItemContainer::iterator ite = m_pInventory->m_belt.end();
	for (; itb != ite; ++itb)
	{
		CWeaponAmmo* pAmmo = smart_cast<CWeaponAmmo*>(*itb);
		if (pAmmo && (pAmmo->cNameSect() == ammo_type))
		{
			res += pAmmo->m_boxCurr;
		}
	}

	itb = m_pInventory->m_ruck.begin();
	ite = m_pInventory->m_ruck.end();
	for (; itb != ite; ++itb)
	{
		CWeaponAmmo* pAmmo = smart_cast<CWeaponAmmo*>(*itb);
		if (pAmmo && (pAmmo->cNameSect() == ammo_type))
		{
			res += pAmmo->m_boxCurr;
		}
	}
	return res;
}

float CWeapon::GetConditionMisfireProbability() const
{
	// modified by Peacemaker [17.10.08]
	//	if(GetCondition() > 0.95f)
	//		return 0.0f;
    float result = 0.0f;
	if (GetCondition() > misfireStartCondition)
        result = 0.0f;
	else if (GetCondition() < misfireEndCondition)
        result = misfireEndProbability;
    else
    {
        //	float mis = misfireProbability+powf(1.f-GetCondition(), 3.f)*misfireConditionK;
        result = misfireStartProbability + (
            (misfireStartCondition - GetCondition()) * // condition goes from 1.f to 0.f
            (misfireEndProbability - misfireStartProbability) / // probability goes from 0.f to 1.f
            ((misfireStartCondition == misfireEndCondition)
                ? // !!!say "No" to devision by zero
                misfireStartCondition
                : (misfireStartCondition - misfireEndCondition))
            );
        
    }
    if (!smart_cast<CActor*>(H_Parent()))
    {
        ::luabind::functor<float> funct;
        if (ai().script_engine().functor("xr_weapon_jam.GetConditionMisfireProbability", funct))
        {
            auto gobj = smart_cast<CGameObject*>(H_Parent());
            result = funct(lua_game_object(), gobj ? gobj->lua_game_object() : nullptr, result);
        }
    }
    clamp(result, 0.0f, 1.f);
	return result;
}

BOOL CWeapon::CheckForMisfire()
{
	if (OnClient()) return FALSE;

	float rnd = ::Random.randF(0.f, 1.f);
	float mp = GetConditionMisfireProbability();
	if (rnd < mp)
	{
		StopShooting();
		bMisfire = true;

		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

bool CWeapon::IsMisfire() const
{
	return bMisfire;
}

void CWeapon::SetMisfireScript(bool b)
{
	bMisfire = b;
}

void CWeapon::Reload()
{
	OnZoomOut();
}

void CWeapon::HUD_VisualBulletUpdate(bool force, int force_idx)
{
	if (!bHasBulletsToHide)
		return;

	if (!GetHUDmode())	return;

	bool hide = true;

	//Msg("Print %d bullets", last_hide_bullet);

	if (last_hide_bullet == bullet_cnt || force) hide = false;

	for (u8 b = 0; b < bullet_cnt; b++)
	{
		u16 bone_id = HudItemData()->m_model->LL_BoneID(bullets_bones[b]);

		if (bone_id != BI_NONE)
			HudItemData()->set_bone_visible(bullets_bones[b], !hide);

		if (b == last_hide_bullet) hide = false;
	}
}

bool CWeapon::IsGrenadeLauncherAttached() const
{
	return (ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
			0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher)) ||
		ALife::eAddonPermanent == m_eGrenadeLauncherStatus;
}

bool CWeapon::IsScopeAttached() const
{
	return (ALife::eAddonAttachable == m_eScopeStatus &&
		0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)) ||
		ALife::eAddonPermanent == m_eScopeStatus;
}

bool CWeapon::IsSilencerAttached() const
{
	return (ALife::eAddonAttachable == m_eSilencerStatus &&
		0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer)) ||
		ALife::eAddonPermanent == m_eSilencerStatus;
}

bool CWeapon::GrenadeLauncherAttachable()
{
	return (ALife::eAddonAttachable == m_eGrenadeLauncherStatus);
}

bool CWeapon::ScopeAttachable()
{
	return (ALife::eAddonAttachable == m_eScopeStatus);
}

bool CWeapon::SilencerAttachable()
{
	return (ALife::eAddonAttachable == m_eSilencerStatus);
}

#define WPN_SCOPE "wpn_scope"
#define WPN_SILENCER "wpn_silencer"
#define WPN_GRENADE_LAUNCHER "wpn_launcher"
#define WPN_SCOPED_HIDE "wpn_scoped_hide"
#define WPN_SCOPED_UNHIDE "wpn_scoped_unhide"

void CWeapon::UpdateHUDAddonsVisibility()
{
	//actor only
	if (!GetHUDmode()) return;

	static shared_str wpn_scope = WPN_SCOPE;
	static shared_str wpn_silencer = WPN_SILENCER;
	static shared_str wpn_grenade_launcher = WPN_GRENADE_LAUNCHER;
	static shared_str wpn_scoped_hide = WPN_SCOPED_HIDE;
	static shared_str wpn_scoped_unhide = WPN_SCOPED_UNHIDE;

	//.	return;

	if (m_modular_attachments) {
		HudItemData()->set_bone_visible(wpn_scope, FALSE, TRUE);
		if (ScopeAttachable())
		{
			HudItemData()->set_bone_visible(wpn_scoped_hide, !IsScopeAttached(), TRUE);
			HudItemData()->set_bone_visible(wpn_scoped_unhide, IsScopeAttached(), TRUE);
		}
	}
	else {
		if (ScopeAttachable())
		{
			HudItemData()->set_bone_visible(wpn_scope, IsScopeAttached());
		}

		if (m_eScopeStatus == ALife::eAddonDisabled)
		{
			HudItemData()->set_bone_visible(wpn_scope, FALSE, TRUE);
		}
		else if (m_eScopeStatus == ALife::eAddonPermanent)
			HudItemData()->set_bone_visible(wpn_scope, TRUE, TRUE);
	}

	if (SilencerAttachable())
	{
		HudItemData()->set_bone_visible(wpn_silencer, IsSilencerAttached());
	}
	if (m_eSilencerStatus == ALife::eAddonDisabled)
	{
		HudItemData()->set_bone_visible(wpn_silencer, FALSE, TRUE);
	}
	else if (m_eSilencerStatus == ALife::eAddonPermanent)
		HudItemData()->set_bone_visible(wpn_silencer, TRUE, TRUE);

	if (GrenadeLauncherAttachable())
	{
		HudItemData()->set_bone_visible(wpn_grenade_launcher, IsGrenadeLauncherAttached());
	}
	if (m_eGrenadeLauncherStatus == ALife::eAddonDisabled)
	{
		HudItemData()->set_bone_visible(wpn_grenade_launcher, FALSE, TRUE);
	}
	else if (m_eGrenadeLauncherStatus == ALife::eAddonPermanent)
		HudItemData()->set_bone_visible(wpn_grenade_launcher, TRUE, TRUE);
}

void CWeapon::UpdateAddonsVisibility()
{
	static shared_str wpn_scope = WPN_SCOPE;
	static shared_str wpn_silencer = WPN_SILENCER;
	static shared_str wpn_grenade_launcher = WPN_GRENADE_LAUNCHER;

	IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual());
	R_ASSERT(pWeaponVisual);

	u16 bone_id;
	UpdateHUDAddonsVisibility();

	pWeaponVisual->CalculateBones_Invalidate();

	bone_id = pWeaponVisual->LL_BoneID(wpn_scope);
    if (ScopeAttachable())
	{
		if (IsScopeAttached())
		{
			if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
		}
		else
		{
			if (pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		}
	}
	if (m_eScopeStatus == ALife::eAddonDisabled && bone_id != BI_NONE &&
		pWeaponVisual->LL_GetBoneVisible(bone_id))
	{
		pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		//		Log("scope", pWeaponVisual->LL_GetBoneVisible		(bone_id));
	}
	bone_id = pWeaponVisual->LL_BoneID(wpn_silencer);
	if (SilencerAttachable())
	{
		if (IsSilencerAttached())
		{
			if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
		}
		else
		{
			if (pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		}
	}
	if (m_eSilencerStatus == ALife::eAddonDisabled && bone_id != BI_NONE &&
		pWeaponVisual->LL_GetBoneVisible(bone_id))
	{
		pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		//		Log("silencer", pWeaponVisual->LL_GetBoneVisible	(bone_id));
	}

	bone_id = pWeaponVisual->LL_BoneID(wpn_grenade_launcher);
	if (GrenadeLauncherAttachable())
	{
		if (IsGrenadeLauncherAttached())
		{
			if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
		}
		else
		{
			isGrenadeLauncherActive = false;
			if (pWeaponVisual->LL_GetBoneVisible(bone_id))
				pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		}
	}
	if (m_eGrenadeLauncherStatus == ALife::eAddonDisabled && bone_id != BI_NONE &&
		pWeaponVisual->LL_GetBoneVisible(bone_id))
	{
		pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
		//		Log("gl", pWeaponVisual->LL_GetBoneVisible			(bone_id));
	}

	// Stage 11: 3P visibility for modular/BaS named scope, silencer, and GL bones.
	if (!m_scopes.empty())
	{
		const bool scope_on = IsScopeAttached();
		const shared_str active_scope = (scope_on && m_cur_scope < m_scopes.size()) ? m_scopes[m_cur_scope] : shared_str();
		for (u32 i = 0; i < m_scopes.size(); ++i)
		{
			const u16 sbone = pWeaponVisual->LL_BoneID(m_scopes[i]);
			if (sbone != BI_NONE)
			{
				const BOOL want = (scope_on && m_scopes[i] == active_scope) ? TRUE : FALSE;
				if (pWeaponVisual->LL_GetBoneVisible(sbone) != want)
					pWeaponVisual->LL_SetBoneVisible(sbone, want, TRUE);
			}
		}
	}
	for (LPCSTR sil_name : { "silencer", "muzzle_silencer" })
	{
		const u16 sbone = pWeaponVisual->LL_BoneID(sil_name);
		if (sbone != BI_NONE && SilencerAttachable())
		{
			const BOOL want = IsSilencerAttached() ? TRUE : FALSE;
			if (pWeaponVisual->LL_GetBoneVisible(sbone) != want)
				pWeaponVisual->LL_SetBoneVisible(sbone, want, TRUE);
		}
	}
	for (LPCSTR gl_name : { "grenade_launcher", "gl" })
	{
		const u16 gbone = pWeaponVisual->LL_BoneID(gl_name);
		if (gbone != BI_NONE && GrenadeLauncherAttachable())
		{
			const BOOL want = IsGrenadeLauncherAttached() ? TRUE : FALSE;
			if (pWeaponVisual->LL_GetBoneVisible(gbone) != want)
				pWeaponVisual->LL_SetBoneVisible(gbone, want, TRUE);
		}
	}
	// Hide detached floating machine-gun belt links on 3P world models (no 3P belt physics).
	for (LPCSTR belt_name : { "ammo_belt", "belt", "link_1", "link_2", "link_3", "link_4", "link_5",
	                          "bullet_1", "bullet_2", "bullet_3", "bullet_4", "bullet_5",
	                          "bullet_6", "bullet_7", "bullet_8", "bullet_9", "bullet_10" })
	{
		const u16 bbone = pWeaponVisual->LL_BoneID(belt_name);
		if (bbone != BI_NONE && pWeaponVisual->LL_GetBoneVisible(bbone))
			pWeaponVisual->LL_SetBoneVisible(bbone, FALSE, TRUE);
	}

	pWeaponVisual->CalculateBones_Invalidate();
	pWeaponVisual->CalculateBones(TRUE);
}

void CWeapon::InitAddons()
{
	UpdateUIScope();
}

bool CWeapon::ZoomHideCrosshair()
{
	if (g_player_hud->m_adjust_mode)
		return false;

	return m_zoom_params.m_bHideCrosshairInZoom || ZoomTexture();
}

float CWeapon::CurrentZoomFactor()
{
	return m_zoom_params.m_fScopeZoomFactor;
};

void CWeapon::OnZoomIn()
{
	if (!owns_view_effects(this))
	{
		m_zoom_params.m_bIsZoomModeNow = true;
		SetZoomFactor(CurrentZoomFactor());
		return;
	}
    //////////
    scope_radius = SDS_Radius(m_zoomtype == 1);

	if ((scope_radius > 0.0) && zoomFlags.test(SDS_SPEED)) {
		sens_multiple = scope_scrollpower;
	}
	else {
		sens_multiple = 1.0f;
	}
    //////////
    
	m_zoom_params.m_bIsZoomModeNow = true;

	if (!firstZoomDone) {
		firstZoomDone = true;

		if (m_zoom_params.m_bUseDynamicZoom) {
			float delta, min_zoom_factor;
			float power = scope_radius > 0.0 ? scope_scrollpower : 1;
			
			if (zoomFlags.test(NEW_ZOOM)) {
				NewGetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, delta, min_zoom_factor, GetZoomFactor() * power, m_zoom_params.m_fMinBaseZoomFactor);
			} else {
				GetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, m_zoom_params.m_fMinBaseZoomFactor, delta, min_zoom_factor);
			}
			
			m_fRTZoomFactor = min_zoom_factor;
		}
	}

	//Msg("m_fRTZoomFactor %f, scope_scrollpower %f", m_fRTZoomFactor, scope_scrollpower);

	if (m_zoom_params.m_bUseDynamicZoom)
		SetZoomFactor(scope_radius > 0.0 ? m_fRTZoomFactor / scope_scrollpower : m_fRTZoomFactor);
	else
		SetZoomFactor(CurrentZoomFactor());

	if (m_zoom_params.m_bZoomDofEnabled && !IsScopeAttached())
		GamePersistent().SetEffectorDOF(m_zoom_params.m_ZoomDof);

	if (GetHUDmode())
		GamePersistent().SetPickableEffectorDOF(true);

	if (m_zoom_params.m_sUseBinocularVision.size() && IsScopeAttached() && NULL == m_zoom_params.m_pVision)
		m_zoom_params.m_pVision = xr_new<CBinocularsVision>(m_zoom_params.m_sUseBinocularVision);

	if (m_zoom_params.m_sUseZoomPostprocess.size() && IsScopeAttached())
	{
		CActor* pA = smart_cast<CActor *>(H_Parent());
		if (pA)
		{
			if (NULL == m_zoom_params.m_pNight_vision)
			{
				m_zoom_params.m_pNight_vision = xr_new<CNightVisionEffector>(
					m_zoom_params.m_sUseZoomPostprocess);
			}
		}
	}

	g_player_hud->updateMovementLayerState();
}

void CWeapon::OnZoomOut()
{
	m_zoom_params.m_bIsZoomModeNow = false;
	if (!owns_view_effects(this))
	{
		m_zoom_params.m_fCurrentZoomFactor = g_fov;
		ResetSubStateTime();
		return;
	}
    if (m_zoom_params.m_bUseDynamicZoom)
    {
        m_fRTZoomFactor = scope_radius > 0.0 ? GetZoomFactor() * scope_scrollpower : GetZoomFactor(); //store current
    }
    
	m_zoom_params.m_fCurrentZoomFactor = g_fov;

	GamePersistent().RestoreEffectorDOF();

	if (GetHUDmode())
		GamePersistent().SetPickableEffectorDOF(false);

	ResetSubStateTime();

	xr_delete(m_zoom_params.m_pVision);
	if (m_zoom_params.m_pNight_vision)
	{
		m_zoom_params.m_pNight_vision->Stop(100000.0f, false);
		xr_delete(m_zoom_params.m_pNight_vision);
	}

	g_player_hud->updateMovementLayerState();
    
    scope_radius = 0.0;
    scope_2dtexactive = 0;
    sens_multiple = 1.0f;

}

CUIWindow* CWeapon::ZoomTexture()
{
	if (UseScopeTexture())
		return m_UIScope;
	else
	{
		if (owns_view_effects(this)) scope_2dtexactive = 0; //crookr
		return NULL;
	}
}

void CWeapon::SwitchState(u32 S)
{
	if (OnClient())
	{
		// The owning netcoop client animates and fires its own weapon. The
		// server copy follows it: it fires the authoritative shots and the
		// other players see the animations.
		if (netcoop::client_owns_hud_item(&CHudItem::object()))
		{
			SetNextState(S);
			OnStateSwitch(S, GetState());
			if (!CHudItem::object().getDestroy())
			{
				NET_Packet P;
				CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
				P.w_u8(u8(S));
				P.w_u8(u8(m_sub_state));
				P.w_u8(m_ammoType);
				P.w_u8(u8(iAmmoElapsed & 0xff));
				P.w_u8(m_set_next_ammoType_on_reload);
				CHudItem::object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
			}
		}
		return;
	}

#ifndef MASTER_GOLD
    if ( bDebug )
    {
        Msg("---Server is going to send GE_WPN_STATE_CHANGE to [%d], weapon_section[%s], parent[%s]",
            S, cNameSect().c_str(), H_Parent() ? H_Parent()->cName().c_str() : "NULL Parent");
    }
#endif // #ifndef MASTER_GOLD

	SetNextState(S);
	if (CHudItem::object().Local() && !CHudItem::object().getDestroy() && m_pInventory && OnServer())
	{
		// !!! Just single entry for given state !!!
		NET_Packet P;
		CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
		P.w_u8(u8(S));
		P.w_u8(u8(m_sub_state));
		P.w_u8(m_ammoType);
		P.w_u8(u8(iAmmoElapsed & 0xff));
		P.w_u8(m_set_next_ammoType_on_reload);
		CHudItem::object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
	}
}

void CWeapon::OnMagazineEmpty()
{
	VERIFY((u32) iAmmoElapsed == m_magazine.size());
}

void CWeapon::reinit()
{
	CShootingObject::reinit();
	CHudItemObject::reinit();
}

void CWeapon::reload(LPCSTR section)
{
	CShootingObject::reload(section);
	CHudItemObject::reload(section);

	m_can_be_strapped = true;
	m_strapped_mode = false;

	if (pSettings->line_exist(section, "strap_bone0"))
		m_strap_bone0 = pSettings->r_string(section, "strap_bone0");
	else
		m_can_be_strapped = false;

	if (pSettings->line_exist(section, "strap_bone1"))
		m_strap_bone1 = pSettings->r_string(section, "strap_bone1");
	else
		m_can_be_strapped = false;

	if (m_eScopeStatus == ALife::eAddonAttachable && m_scopes.size())
	{
		m_addon_holder_range_modifier = READ_IF_EXISTS(pSettings, r_float, GetScopeName(), "holder_range_modifier",
		                                               m_holder_range_modifier);
		m_addon_holder_fov_modifier = READ_IF_EXISTS(pSettings, r_float, GetScopeName(), "holder_fov_modifier",
		                                             m_holder_fov_modifier);
	}
	else
	{
		m_addon_holder_range_modifier = m_holder_range_modifier;
		m_addon_holder_fov_modifier = m_holder_fov_modifier;
	}

	{
		Fvector pos, ypr;
		pos = pSettings->r_fvector3(section, "position");
		ypr = pSettings->r_fvector3(section, "orientation");
		ypr.mul(PI / 180.f);

		m_Offset.setHPB(ypr.x, ypr.y, ypr.z);
		m_Offset.translate_over(pos);
	}
	// Stage 11: clamp extreme modded 3P world offsets so weapons sit cleanly in hands,
	// and fix axe/melee handle orientation in bip01_r_hand.
	clamp(m_Offset.c.x, -0.08f, 0.08f);
	clamp(m_Offset.c.y, -0.08f, 0.08f);
	clamp(m_Offset.c.z, -0.10f, 0.12f);
	if (section && (strstr(section, "axe") || strstr(section, "tomahawk") || strstr(section, "hatchet") || strstr(section, "shovel") || strstr(section, "hammer")))
	{
		Fmatrix axe_fix;
		axe_fix.setXYZ(0.f, 0.f, -PI_DIV_2 * 0.5f);
		axe_fix.c.set(0.01f, -0.02f, 0.02f);
		m_Offset.mulB_43(axe_fix);
	}
	m_netcoop_base_offset = m_Offset;
	m_netcoop_base_offset_ready = true;
	netcoop_load_prone_attachment(section);

	m_StrapOffset = m_Offset;
	if (pSettings->line_exist(section, "strap_position") && pSettings->line_exist(section, "strap_orientation"))
	{
		Fvector pos, ypr;
		pos = pSettings->r_fvector3(section, "strap_position");
		ypr = pSettings->r_fvector3(section, "strap_orientation");
		ypr.mul(PI / 180.f);

		m_StrapOffset.setHPB(ypr.x, ypr.y, ypr.z);
		m_StrapOffset.translate_over(pos);
	}
	else
		m_can_be_strapped = false;

	m_ef_main_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_main_weapon_type", u32(-1));
	m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_weapon_type", u32(-1));
}

// demonized: World model on stalkers adjustments
void CWeapon::set_mOffset(Fvector position, Fvector orientation) {
	orientation.mul(PI / 180.f);

	m_Offset.setHPB(orientation.x, orientation.y, orientation.z);
	m_Offset.translate_over(position);
}

void CWeapon::set_mStrapOffset(Fvector position, Fvector orientation) {
	orientation.mul(PI / 180.f);

	m_StrapOffset.setHPB(orientation.x, orientation.y, orientation.z);
	m_StrapOffset.translate_over(position);
}

void CWeapon::create_physic_shell()
{
	CPhysicsShellHolder::create_physic_shell();
}

bool CWeapon::ActivationSpeedOverriden(Fvector& dest, bool clear_override)
{
	if (m_activation_speed_is_overriden)
	{
		if (clear_override)
		{
			m_activation_speed_is_overriden = false;
		}

		dest = m_overriden_activation_speed;
		return true;
	}

	return false;
}

void CWeapon::SetActivationSpeedOverride(Fvector const& speed)
{
	m_overriden_activation_speed = speed;
	m_activation_speed_is_overriden = true;
}

void CWeapon::activate_physic_shell()
{
	UpdateXForm();
	CPhysicsShellHolder::activate_physic_shell();
}

void CWeapon::setup_physic_shell()
{
	CPhysicsShellHolder::setup_physic_shell();
}

bool CWeapon::can_kill() const
{
	if (GetSuitableAmmoTotal(true) || m_ammoTypes.empty())
		return (true);

	return (false);
}

CInventoryItem* CWeapon::can_kill(CInventory* inventory) const
{
	if (const_cast<CWeapon*>(this)->unlimited_ammo() || GetAmmoElapsed() || m_ammoTypes.empty())
		return (const_cast<CWeapon*>(this));

	TIItemContainer::iterator I = inventory->m_all.begin();
	TIItemContainer::iterator E = inventory->m_all.end();
	for (; I != E; ++I)
	{
		CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(*I);
		if (!inventory_item)
			continue;

		xr_vector<shared_str>::const_iterator i = std::find(m_ammoTypes.begin(), m_ammoTypes.end(),
		                                                    inventory_item->object().cNameSect());
		if (i != m_ammoTypes.end())
			return (inventory_item);
	}

	return (0);
}

const CInventoryItem* CWeapon::can_kill(const xr_vector<const CGameObject*>& items) const
{
	if (const_cast<CWeapon*>(this)->unlimited_ammo() || m_ammoTypes.empty())
		return (this);

	xr_vector<const CGameObject*>::const_iterator I = items.begin();
	xr_vector<const CGameObject*>::const_iterator E = items.end();
	for (; I != E; ++I)
	{
		const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(*I);
		if (!inventory_item)
			continue;

		xr_vector<shared_str>::const_iterator i = std::find(m_ammoTypes.begin(), m_ammoTypes.end(),
		                                                    inventory_item->object().cNameSect());
		if (i != m_ammoTypes.end())
			return (inventory_item);
	}

	return (0);
}

bool CWeapon::ready_to_kill() const
{
	//Alundaio
	const CInventoryOwner* io = smart_cast<const CInventoryOwner*>(H_Parent());
	if (!io)
		return false;

	if (io->inventory().ActiveItem() == NULL || io->inventory().ActiveItem()->object().ID() != ID())
		return false;
	//-Alundaio
	return (
		!IsMisfire() &&
		((GetState() == eIdle) || (GetState() == eFire) || (GetState() == eFire2)) &&
		GetAmmoElapsed()
	);
}

void CWeapon::InterpolateOffset(Fvector& current, const Fvector& target, const float factor) const
{
	if (target.similar(current, EPS))
	{
		current.set(target);
	}
	else
	{
		Fvector diff;
		diff.set(target);
		diff.sub(current);
		diff.mul(factor * 2.5f);
		current.add(diff);
	}
}

// Обновление координат текущего худа
void CWeapon::UpdateHudAdditional(Fmatrix& trans)
{
	CActor* pActor = smart_cast<CActor*>(H_Parent());
	if (!pActor)
		return;

	if (IsZoomed() && (pActor->is_safemode()))
		OnZoomOut();

	attachable_hud_item* hi = HudItemData();
	attachable_hud_item* si = g_player_hud->attached_item(SCOPE_ATTACH_IDX);
	R_ASSERT(hi);

	u8 idx = GetCurrentHudOffsetIdx();

	//============= Поворот ствола во время аима =============//
	{
		Fvector curr_offs, curr_rot, curr_aim_rot;
		curr_aim_rot.set(0, 0, 0);

		if ((idx == 1 || idx == 3) && m_modular_attachments) {
			if (si) {
				curr_offs.set(hi->attach_base_offset_pos());
				curr_rot.set(hi->attach_base_offset_rot());

				curr_offs.sub(hi->attach_mount_offset_pos());
				curr_rot.sub(hi->attach_mount_offset_rot());

				Fvector aim_offs;
				if (idx == 1) {
					aim_offs.set(si->aim_offset_pos());
					curr_aim_rot.set(si->aim_offset_rot());
				} else {
					aim_offs.set(si->alt_aim_offset_pos());
					curr_aim_rot.set(si->alt_aim_offset_rot());
				}
				aim_offs.mul(hi->attach_scale());
				curr_offs.add(aim_offs);
			} else {
				curr_offs.set(hi->attach_base_offset_pos());
				curr_rot.set(hi->attach_base_offset_rot());

				curr_offs.add(hi->aim_offset_pos());
				curr_rot.add(hi->aim_offset_rot());
			}
		}
		else if (g_player_hud->m_adjust_mode)
		{
			if (idx == 0)
			{
				curr_offs = g_player_hud->m_adjust_offset[0][5]; //pos,normal2
				curr_rot = g_player_hud->m_adjust_offset[1][5]; //rot,normal2
			}
			else
			{
				curr_offs = g_player_hud->m_adjust_offset[0][idx]; //pos,aim
				curr_rot = g_player_hud->m_adjust_offset[1][idx]; //rot,aim
			}
		}
		else
		{
			if (idx == 0)
			{
				curr_offs = hi->m_measures.m_hands_offset[0][5]; //pos,normal2
				curr_rot = hi->m_measures.m_hands_offset[1][5]; //pos,normal2
			}
			else {
				curr_offs = hi->m_measures.m_hands_offset[0][idx]; //pos,aim
				curr_rot = hi->m_measures.m_hands_offset[1][idx]; //rot,aim
			}
		}
		
		float factor;
		
		if (idx == 4 || last_idx == 4)
			factor = Device.fTimeDelta / m_fSafeModeRotateTime;
		else
			factor = Device.fTimeDelta /
			(m_zoom_params.m_fZoomRotateTime * cur_silencer_koef.zoom_rotate_time * cur_scope_koef.zoom_rotate_time
					* cur_launcher_koef.zoom_rotate_time);

		InterpolateOffset(m_hud_offset[0], curr_offs, factor);
		InterpolateOffset(m_hud_offset[1], curr_rot, factor);
		InterpolateOffset(m_hud_aim_rot, curr_aim_rot, factor);

		// Remove pending state before weapon has fully moved to the new position to remove some delay
		if (curr_offs.similar(m_hud_offset[0], .02f) && curr_rot.similar(m_hud_offset[1], .02f))
		{
			if ((idx == 4 || last_idx == 4) && IsPending()) SetPending(FALSE);
			last_idx = idx;
		}

		Fmatrix hud_rotation;
		hud_rotation.identity();
		hud_rotation.setHPB(m_hud_aim_rot);
		trans.mulB_43(hud_rotation);

		hud_rotation.identity();
		hud_rotation.rotateX(m_hud_offset[1].x);

		Fmatrix hud_rotation_y;
		hud_rotation_y.identity();
		hud_rotation_y.rotateY(m_hud_offset[1].y);
		hud_rotation.mulA_43(hud_rotation_y);

		hud_rotation_y.identity();
		hud_rotation_y.rotateZ(m_hud_offset[1].z);
		hud_rotation.mulA_43(hud_rotation_y);
		hud_rotation.translate_over(m_hud_offset[0]);
		trans.mulB_43(hud_rotation);

		if (pActor->IsZoomAimingMode())
			m_zoom_params.m_fZoomRotationFactor += factor;
		else
			m_zoom_params.m_fZoomRotationFactor -= factor;

		clamp(m_zoom_params.m_fZoomRotationFactor, 0.f, 1.f);
	}

	//============= Подготавливаем общие переменные =============//
	clamp(idx, u8(0), u8(1));
	bool bForAim = (idx == 1);

	static float fAvgTimeDelta = Device.fTimeDelta;
	fAvgTimeDelta = _inertion(fAvgTimeDelta, Device.fTimeDelta, 0.8f);

	//============= Сдвиг оружия при стрельбе =============//
	if (hi->m_measures.m_shooting_params.bShootShake)
	{
		// Параметры сдвига
		float fShootingReturnSpeedMod = _lerp(
			hi->m_measures.m_shooting_params.m_ret_speed,
			hi->m_measures.m_shooting_params.m_ret_speed_aim,
			m_zoom_params.m_fZoomRotationFactor);

		float fShootingBackwOffset = _lerp(
			hi->m_measures.m_shooting_params.m_shot_offset_BACKW.x,
			hi->m_measures.m_shooting_params.m_shot_offset_BACKW.y,
			m_zoom_params.m_fZoomRotationFactor);

		Fvector4 vShOffsets; // x = L, y = R, z = U, w = D
		vShOffsets.x = _lerp(
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD.x,
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD_aim.x,
			m_zoom_params.m_fZoomRotationFactor);
		vShOffsets.y = _lerp(
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD.y,
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD_aim.y,
			m_zoom_params.m_fZoomRotationFactor);
		vShOffsets.z = _lerp(
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD.z,
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD_aim.z,
			m_zoom_params.m_fZoomRotationFactor);
		vShOffsets.w = _lerp(
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD.w,
			hi->m_measures.m_shooting_params.m_shot_max_offset_LRUD_aim.w,
			m_zoom_params.m_fZoomRotationFactor);

		// Плавное затухание сдвига от стрельбы (основное, но без линейной никогда не опустит до полного 0.0f)
		m_fLR_ShootingFactor *= clampr(1.f - fAvgTimeDelta * fShootingReturnSpeedMod, 0.0f, 1.0f);
		m_fUD_ShootingFactor *= clampr(1.f - fAvgTimeDelta * fShootingReturnSpeedMod, 0.0f, 1.0f);
		m_fBACKW_ShootingFactor *= clampr(1.f - fAvgTimeDelta * fShootingReturnSpeedMod, 0.0f, 1.0f);

		// Минимальное линейное затухание сдвига от стрельбы при покое (горизонталь)
		{
			float fRetSpeedMod = fShootingReturnSpeedMod * 0.125f;
			if (m_fLR_ShootingFactor < 0.0f)
			{
				m_fLR_ShootingFactor += fAvgTimeDelta * fRetSpeedMod;
				clamp(m_fLR_ShootingFactor, -1.0f, 0.0f);
			}
			else
			{
				m_fLR_ShootingFactor -= fAvgTimeDelta * fRetSpeedMod;
				clamp(m_fLR_ShootingFactor, 0.0f, 1.0f);
			}
		}

		// Минимальное линейное затухание сдвига от стрельбы при покое (вертикаль)
		{
			float fRetSpeedMod = fShootingReturnSpeedMod * 0.125f;
			if (m_fUD_ShootingFactor < 0.0f)
			{
				m_fUD_ShootingFactor += fAvgTimeDelta * fRetSpeedMod;
				clamp(m_fUD_ShootingFactor, -1.0f, 0.0f);
			}
			else
			{
				m_fUD_ShootingFactor -= fAvgTimeDelta * fRetSpeedMod;
				clamp(m_fUD_ShootingFactor, 0.0f, 1.0f);
			}
		}

		// Минимальное линейное затухание сдвига от стрельбы при покое (вперёд\назад)
		{
			float fRetSpeedMod = fShootingReturnSpeedMod * 0.125f;
			m_fBACKW_ShootingFactor -= fAvgTimeDelta * fRetSpeedMod;
			clamp(m_fBACKW_ShootingFactor, 0.0f, 1.0f);
		}

		// Применяем сдвиг от стрельбы к худу
		{
			float fLR_lim = (m_fLR_ShootingFactor < 0.0f ? vShOffsets.x : vShOffsets.y);
			float fUD_lim = (m_fUD_ShootingFactor < 0.0f ? vShOffsets.z : vShOffsets.w);

			Fvector curr_offs;
			curr_offs = {
				fLR_lim * m_fLR_ShootingFactor, fUD_lim * -1.f * m_fUD_ShootingFactor,
				-1.f * fShootingBackwOffset * m_fBACKW_ShootingFactor
			};

			m_shoot_shake_mat.translate_over(curr_offs);
			trans.mulB_43(m_shoot_shake_mat);
		}
	}

	//======== Проверяем доступность инерции и стрейфа ========//
	if (!g_player_hud->inertion_allowed())
		return;

	float fYMag = pActor->fFPCamYawMagnitude;
	float fPMag = pActor->fFPCamPitchMagnitude;

	//============= Боковой стрейф с оружием =============//
	// Рассчитываем фактор боковой ходьбы
	float fStrafeMaxTime = hi->m_measures.m_strafe_offset[2][idx].y;
	// Макс. время в секундах, за которое мы наклонимся из центрального положения
	if (fStrafeMaxTime <= EPS)
		fStrafeMaxTime = 0.01f;

	float fStepPerUpd = fAvgTimeDelta / fStrafeMaxTime; // Величина изменение фактора поворота

	// Добавляем боковой наклон от движения камеры
	float fCamReturnSpeedMod = 1.5f;
	// Восколько ускоряем нормализацию наклона, полученного от движения камеры (только от бедра)

	// Высчитываем минимальную скорость поворота камеры для начала инерции
	float fStrafeMinAngle = _lerp(
		hi->m_measures.m_strafe_offset[3][0].y,
		hi->m_measures.m_strafe_offset[3][1].y,
		m_zoom_params.m_fZoomRotationFactor);

	// Высчитываем мксимальный наклон от поворота камеры
	float fCamLimitBlend = _lerp(
		hi->m_measures.m_strafe_offset[3][0].x,
		hi->m_measures.m_strafe_offset[3][1].x,
		m_zoom_params.m_fZoomRotationFactor);

	// Считаем стрейф от поворота камеры
	if (abs(fYMag) > (m_fLR_CameraFactor == 0.0f ? fStrafeMinAngle : 0.0f))
	{
		//--> Камера крутится по оси Y
		m_fLR_CameraFactor -= (fYMag * fAvgTimeDelta * 0.75f);
		clamp(m_fLR_CameraFactor, -fCamLimitBlend, fCamLimitBlend);
	}
	else
	{
		//--> Камера не поворачивается - убираем наклон
		if (m_fLR_CameraFactor < 0.0f)
		{
			m_fLR_CameraFactor += fStepPerUpd * (bForAim ? 1.0f : fCamReturnSpeedMod);
			clamp(m_fLR_CameraFactor, -fCamLimitBlend, 0.0f);
		}
		else
		{
			m_fLR_CameraFactor -= fStepPerUpd * (bForAim ? 1.0f : fCamReturnSpeedMod);
			clamp(m_fLR_CameraFactor, 0.0f, fCamLimitBlend);
		}
	}

	// Добавляем боковой наклон от ходьбы вбок
	float fChangeDirSpeedMod = 3;
	// Восколько быстро меняем направление направление наклона, если оно в другую сторону от текущего
	u32 iMovingState = pActor->MovingState();
	if ((iMovingState & mcLStrafe) != 0)
	{
		// Движемся влево
		float fVal = (m_fLR_MovingFactor > 0.f ? fStepPerUpd * fChangeDirSpeedMod : fStepPerUpd);
		m_fLR_MovingFactor -= fVal;
	}
	else if ((iMovingState & mcRStrafe) != 0)
	{
		// Движемся вправо
		float fVal = (m_fLR_MovingFactor < 0.f ? fStepPerUpd * fChangeDirSpeedMod : fStepPerUpd);
		m_fLR_MovingFactor += fVal;
	}
	else
	{
		// Двигаемся в любом другом направлении - плавно убираем наклон
		if (m_fLR_MovingFactor < 0.0f)
		{
			if (g_use_non_linear_inertia)
			{
				m_fLR_MovingFactor += fStepPerUpd * (0.1f - 2.f * m_fLR_MovingFactor);
			}
			else
			{
				m_fLR_MovingFactor += fStepPerUpd;
			}
			clamp(m_fLR_MovingFactor, -1.0f, 0.0f);
		}
		else
		{
			if (g_use_non_linear_inertia)
			{
				m_fLR_MovingFactor -= fStepPerUpd * (0.1f + 2.f * m_fLR_MovingFactor);
			}
			else
			{
				m_fLR_MovingFactor -= fStepPerUpd;
			}
			clamp(m_fLR_MovingFactor, 0.0f, 1.0f);
		}
	}
	clamp(m_fLR_MovingFactor, -1.0f, 1.0f); // Фактор боковой ходьбы не должен превышать эти лимиты

	// Вычисляем и нормализируем итоговый фактор наклона
	float fLR_Factor = m_fLR_MovingFactor; 
	fLR_Factor += m_fLR_CameraFactor;

	clamp(fLR_Factor, -1.0f, 1.0f); // Фактор боковой ходьбы не должен превышать эти лимиты

	// Производим наклон ствола для нормального режима и аима
	for (int _idx = 0; _idx <= 1; _idx++) //<-- Для плавного перехода
	{
		bool bEnabled = (hi->m_measures.m_strafe_offset[2][_idx].x != 0.0f);
		if (!bEnabled)
			continue;

		Fvector curr_offs, curr_rot;

		// Смещение позиции худа в стрейфе
		curr_offs = hi->m_measures.m_strafe_offset[0][_idx]; // pos
		curr_offs.mul(fLR_Factor); // Умножаем на фактор стрейфа

		// Поворот худа в стрейфе
		curr_rot = hi->m_measures.m_strafe_offset[1][_idx]; // rot
		curr_rot.mul(-PI / 180.f); // Преобразуем углы в радианы
		curr_rot.mul(fLR_Factor); // Умножаем на фактор стрейфа

		// Мягкий переход между бедром \ прицелом
		if (_idx == 0)
		{
			// От бедра
			curr_offs.mul(1.f - m_zoom_params.m_fZoomRotationFactor);
			curr_rot.mul(1.f - m_zoom_params.m_fZoomRotationFactor);
		}
		else
		{
			// Во время аима
			curr_offs.mul(m_zoom_params.m_fZoomRotationFactor);
			curr_rot.mul(m_zoom_params.m_fZoomRotationFactor);
		}

		Fmatrix hud_rotation;
		Fmatrix hud_rotation_y;

		hud_rotation.identity();
		hud_rotation.rotateX(curr_rot.x);

		hud_rotation_y.identity();
		hud_rotation_y.rotateY(curr_rot.y);
		hud_rotation.mulA_43(hud_rotation_y);

		hud_rotation_y.identity();
		hud_rotation_y.rotateZ(curr_rot.z);
		hud_rotation.mulA_43(hud_rotation_y);

		hud_rotation.translate_over(curr_offs);
		trans.mulB_43(hud_rotation);
	}

	//============= Инерция оружия =============//
	// Параметры инерции
	float fInertiaSpeedMod = _lerp(
		hi->m_measures.m_inertion_params.m_tendto_speed,
		hi->m_measures.m_inertion_params.m_tendto_speed_aim,
		m_zoom_params.m_fZoomRotationFactor);

	float fInertiaReturnSpeedMod = _lerp(
		hi->m_measures.m_inertion_params.m_tendto_ret_speed,
		hi->m_measures.m_inertion_params.m_tendto_ret_speed_aim,
		m_zoom_params.m_fZoomRotationFactor);

	float fInertiaMinAngle = _lerp(
		hi->m_measures.m_inertion_params.m_min_angle,
		hi->m_measures.m_inertion_params.m_min_angle_aim,
		m_zoom_params.m_fZoomRotationFactor);

	Fvector4 vIOffsets; // x = L, y = R, z = U, w = D
	vIOffsets.x = _lerp(
		hi->m_measures.m_inertion_params.m_offset_LRUD.x,
		hi->m_measures.m_inertion_params.m_offset_LRUD_aim.x,
		m_zoom_params.m_fZoomRotationFactor);
	vIOffsets.y = _lerp(
		hi->m_measures.m_inertion_params.m_offset_LRUD.y,
		hi->m_measures.m_inertion_params.m_offset_LRUD_aim.y,
		m_zoom_params.m_fZoomRotationFactor);
	vIOffsets.z = _lerp(
		hi->m_measures.m_inertion_params.m_offset_LRUD.z,
		hi->m_measures.m_inertion_params.m_offset_LRUD_aim.z,
		m_zoom_params.m_fZoomRotationFactor);
	vIOffsets.w = _lerp(
		hi->m_measures.m_inertion_params.m_offset_LRUD.w,
		hi->m_measures.m_inertion_params.m_offset_LRUD_aim.w,
		m_zoom_params.m_fZoomRotationFactor);

	// Высчитываем инерцию из поворотов камеры
	bool bIsInertionPresent = m_fLR_InertiaFactor != 0.0f || m_fUD_InertiaFactor != 0.0f;
	if (abs(fYMag) > fInertiaMinAngle || bIsInertionPresent)
	{
		float fSpeed = fInertiaSpeedMod;
		if (fYMag > 0.0f && m_fLR_InertiaFactor > 0.0f ||
			fYMag < 0.0f && m_fLR_InertiaFactor < 0.0f)
		{
			fSpeed *= 2.f; //--> Ускоряем инерцию при движении в противоположную сторону
		}

		m_fLR_InertiaFactor -= (fYMag * fAvgTimeDelta * fSpeed); // Горизонталь (м.б. > |1.0|)
	}

	if (abs(fPMag) > fInertiaMinAngle || bIsInertionPresent)
	{
		float fSpeed = fInertiaSpeedMod;
		if (fPMag > 0.0f && m_fUD_InertiaFactor > 0.0f ||
			fPMag < 0.0f && m_fUD_InertiaFactor < 0.0f)
		{
			fSpeed *= 2.f; //--> Ускоряем инерцию при движении в противоположную сторону
		}

		m_fUD_InertiaFactor -= (fPMag * fAvgTimeDelta * fSpeed); // Вертикаль (м.б. > |1.0|)
	}

	clamp(m_fLR_InertiaFactor, -1.0f, 1.0f);
	clamp(m_fUD_InertiaFactor, -1.0f, 1.0f);

	// Плавное затухание инерции (основное, но без линейной никогда не опустит инерцию до полного 0.0f)
	m_fLR_InertiaFactor *= clampr(1.f - fAvgTimeDelta * fInertiaReturnSpeedMod, 0.0f, 1.0f);
	m_fUD_InertiaFactor *= clampr(1.f - fAvgTimeDelta * fInertiaReturnSpeedMod, 0.0f, 1.0f);

	// Минимальное линейное затухание инерции при покое (горизонталь)
	if (fYMag == 0.0f)
	{
		float fRetSpeedMod = (fYMag == 0.0f ? 1.0f : 0.75f) * (fInertiaReturnSpeedMod * 0.075f);
		if (m_fLR_InertiaFactor < 0.0f)
		{
			if (g_use_non_linear_inertia)
			{
				m_fLR_InertiaFactor += (0.3f - m_fLR_InertiaFactor) * fAvgTimeDelta * fRetSpeedMod;
			}
			else
			{
				m_fLR_InertiaFactor += fAvgTimeDelta * fRetSpeedMod;
			}
			clamp(m_fLR_InertiaFactor, -1.0f, 0.0f);
		}
		else
		{
			if (g_use_non_linear_inertia)
			{
				m_fLR_InertiaFactor -= (0.3f + m_fLR_InertiaFactor) * fAvgTimeDelta * fRetSpeedMod;
			}
			else
			{
				m_fLR_InertiaFactor -= fAvgTimeDelta * fRetSpeedMod;
			}
			clamp(m_fLR_InertiaFactor, 0.0f, 1.0f);
		}
	}

	// Минимальное линейное затухание инерции при покое (вертикаль)
	if (fPMag == 0.0f)
	{
		float fRetSpeedMod = (fPMag == 0.0f ? 1.0f : 0.75f) * (fInertiaReturnSpeedMod * 0.075f);
		if (m_fUD_InertiaFactor < 0.0f)
		{
			if (g_use_non_linear_inertia)
			{
				m_fUD_InertiaFactor += (0.3f - m_fUD_InertiaFactor) * fAvgTimeDelta * fRetSpeedMod;
			}
			else
			{
				m_fUD_InertiaFactor += fAvgTimeDelta * fRetSpeedMod;
			}
			clamp(m_fUD_InertiaFactor, -1.0f, 0.0f);
		}
		else
		{
			if (g_use_non_linear_inertia)
			{
				m_fUD_InertiaFactor -= (0.3f + m_fUD_InertiaFactor) * fAvgTimeDelta * fRetSpeedMod;
			}
			else
			{
				m_fUD_InertiaFactor -= fAvgTimeDelta * fRetSpeedMod;
			}
			clamp(m_fUD_InertiaFactor, 0.0f, 1.0f);
		}
	}

	// Применяем инерцию к худу
	float fLR_lim = (m_fLR_InertiaFactor < 0.0f ? vIOffsets.x : vIOffsets.y);
	float fUD_lim = (m_fUD_InertiaFactor < 0.0f ? vIOffsets.z : vIOffsets.w);

	Fvector curr_offs;
	curr_offs = {fLR_lim * -1.f * m_fLR_InertiaFactor, fUD_lim * m_fUD_InertiaFactor, 0.0f};

	// PrivatePirate: rotate inertia offset around Z axis to compensate roll
	Fmatrix R;
	R.rotateZ(-m_hud_offset[1].z);
	R.transform_dir(curr_offs);

	Fmatrix hud_rotation;
	hud_rotation.identity();
	hud_rotation.translate_over(curr_offs);
	trans.mulB_43(hud_rotation);
}

// Добавить эффект сдвига оружия от выстрела
void CWeapon::AddHUDShootingEffect()
{
	if (IsHidden() || ParentIsActor() == false)
		return;

	// Отдача назад
	m_fBACKW_ShootingFactor = 1.0f;

	// Отдача в бока
	float fPowerMin = 0.0f;
	attachable_hud_item* hi = HudItemData();
	if (hi != nullptr)
	{
		if (!hi->m_measures.m_shooting_params.bShootShake)
			return;
		fPowerMin = clampr(hi->m_measures.m_shooting_params.m_min_LRUD_power, 0.0f, 0.99f);
	}

	float fPowerRnd = 1.0f - fPowerMin;

	m_fLR_ShootingFactor = ::Random.randF(-fPowerRnd, fPowerRnd);
	m_fLR_ShootingFactor += (m_fLR_ShootingFactor >= 0.0f ? fPowerMin : -fPowerMin);

	m_fUD_ShootingFactor = ::Random.randF(-fPowerRnd, fPowerRnd);
	m_fUD_ShootingFactor += (m_fUD_ShootingFactor >= 0.0f ? fPowerMin : -fPowerMin);
}


void CWeapon::SetAmmoElapsed(int ammo_count)
{
	iAmmoElapsed = ammo_count;

	u32 uAmmo = u32(iAmmoElapsed);

	if (uAmmo != m_magazine.size())
	{
		if (uAmmo > m_magazine.size())
		{
			CCartridge l_cartridge;
			l_cartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType, m_APk);
			while (uAmmo > m_magazine.size())
				m_magazine.push_back(l_cartridge);
		}
		else
		{
			while (uAmmo < m_magazine.size())
				m_magazine.pop_back();
		};
	};
}

void CWeapon::netcoop_set_magazine(u8 ammo_type, const u8* types, const u16* counts, u32 runs)
{
	if (m_ammoTypes.empty()) return;
	if (ammo_type < m_ammoTypes.size()) m_ammoType = ammo_type;
	// Shots take rounds from the top: when the server's magazine is a bottom
	// part of ours, drop the rest instead of loading every cartridge again.
	u32 total = 0, index = 0;
	bool prefix = true;
	for (u32 r = 0; r < runs && prefix; ++r)
	{
		total += counts[r];
		for (u16 i = 0; i < counts[r] && prefix; ++i, ++index)
			prefix = index < m_magazine.size() && m_magazine[index].m_LocalAmmoType == types[r];
	}
	if (prefix && total <= m_magazine.size())
	{
		m_magazine.resize(total);
		iAmmoElapsed = int(total);
		m_BriefInfo_CalcFrame = 0;
		return;
	}
	m_magazine.clear();
	for (u32 r = 0; r < runs; ++r)
	{
		if (types[r] >= m_ammoTypes.size()) continue;
		CCartridge cartridge;
		cartridge.Load(m_ammoTypes[types[r]].c_str(), types[r], m_APk);
		for (u16 i = 0; i < counts[r]; ++i)
			m_magazine.push_back(cartridge);
	}
	iAmmoElapsed = int(m_magazine.size());
	m_BriefInfo_CalcFrame = 0;
}

void CWeapon::netcoop_set_addons(u8 flags)
{
	if (m_flagsAddOnState == flags) return;
	m_flagsAddOnState = flags;
	InitAddons();
	UpdateAddonsVisibility();
	m_BriefInfo_CalcFrame = 0;
}

void CWeapon::netcoop_apply_stance(bool alt_aim, bool laser_on, u8 scope_idx)
{
	m_netcoop_alt_aim = alt_aim;
	m_netcoop_laser_on = laser_on;
	if (!m_scopes.empty() && scope_idx < m_scopes.size() && m_cur_scope != scope_idx)
	{
		m_cur_scope = scope_idx;
		InitAddons();
		UpdateAddonsVisibility();
	}
	if (!m_netcoop_laser_on && m_netcoop_laser_dot)
		m_netcoop_laser_dot.destroy();
}

void CWeapon::netcoop_update_tp_laser()
{
	if (!netcoop::pure_client() || !m_netcoop_laser_on || !H_Parent() || H_Parent() == Level().CurrentEntity() || !getVisible())
	{
		if (m_netcoop_laser_dot) m_netcoop_laser_dot.destroy();
		return;
	}
	Fvector start = XFORM().c;
	Fvector dir = XFORM().k;
	if (fis_zero(dir.square_magnitude())) return;
	dir.normalize();
	collide::rq_result rq;
	float dist = 60.f;
	if (Level().ObjectSpace.RayPick(start, dir, dist, collide::rqtBoth, rq, H_Parent()))
		dist = _max(0.2f, rq.range - 0.05f);
	Fvector hit_pos;
	hit_pos.mad(start, dir, dist);
	if (!m_netcoop_laser_dot)
	{
		m_netcoop_laser_dot = ::Render->light_create();
		m_netcoop_laser_dot->set_type(IRender_Light::POINT);
		m_netcoop_laser_dot->set_shadow(false);
		m_netcoop_laser_dot->set_color(0.15f, 1.0f, 0.25f);
		m_netcoop_laser_dot->set_range(0.45f);
	}
	m_netcoop_laser_dot->set_active(true);
	m_netcoop_laser_dot->set_position(hit_pos);
}

u32 CWeapon::ef_main_weapon_type() const
{
	VERIFY(m_ef_main_weapon_type != u32(-1));
	return (m_ef_main_weapon_type);
}

u32 CWeapon::ef_weapon_type() const
{
	VERIFY(m_ef_weapon_type != u32(-1));
	return (m_ef_weapon_type);
}

bool CWeapon::IsNecessaryItem(const shared_str& item_sect)
{
	return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end());
}

void CWeapon::modify_holder_params(float& range, float& fov) const
{
	if (!IsScopeAttached())
	{
		inherited::modify_holder_params(range, fov);
		return;
	}
	range *= m_addon_holder_range_modifier;
	fov *= m_addon_holder_fov_modifier;
}

bool CWeapon::render_item_ui_query()
{
	if (!m_pInventory)
		return false;
	bool b_is_active_item = (m_pInventory->ActiveItem() == this);
	bool res = b_is_active_item && IsZoomed() && ZoomHideCrosshair() && ZoomTexture() && !IsRotatingToZoom();
	return res;
}

void CWeapon::render_item_ui()
{
	if (m_zoom_params.m_pVision)
		m_zoom_params.m_pVision->Draw();

	if (!ZoomTexture())
		return;

	ZoomTexture()->Update();
	ZoomTexture()->Draw();

	//crookr
	scope_2dtexactive = ZoomTexture()->IsShown() ? 1 : 0;
}

bool CWeapon::unlimited_ammo()
{
	return m_pInventory && inventory_owner().unlimited_ammo() &&
		m_DefaultCartridge.m_flags.test(CCartridge::cfCanBeUnlimited);
};

float CWeapon::GetMagazineWeight(const decltype(CWeapon::m_magazine)& mag) const
{
	float res = 0;
	const char* last_type = nullptr;
	float last_ammo_weight = 0;
	for (auto& c : mag)
	{
		// Usually ammos in mag have same type, use this fact to improve performance
		if (last_type != c.m_ammoSect.c_str())
		{
			last_type = c.m_ammoSect.c_str();
			last_ammo_weight = c.Weight();
		}
		res += last_ammo_weight;
	}
	return res;
}

void CWeapon::AmmoTypeForEach(const ::luabind::functor<bool> &funct)
{
	for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i)
	{
		if (funct(i, *m_ammoTypes[i]))
			break;
	}
}

float CWeapon::Weight() const
{
	float res = CInventoryItemObject::Weight();

	if (IsGrenadeLauncherAttached() && GetGrenadeLauncherName().size())
	{
		res += pSettings->r_float(GetGrenadeLauncherName(), "inv_weight");
	}
	if (IsScopeAttached() && m_scopes.size())
	{
		res += pSettings->r_float(GetScopeName(), "inv_weight");
	}
	if (IsSilencerAttached() && GetSilencerName().size())
	{
		res += pSettings->r_float(GetSilencerName(), "inv_weight");
	}

	res += GetMagazineWeight(m_magazine);
	return res;
}

bool CWeapon::show_crosshair()
{
	if (psCrosshair_Flags.is(CROSSHAIR_SHOW_ALWAYS))
		return true;

	return !IsPending() && (!IsZoomed() || !ZoomHideCrosshair());
}

bool CWeapon::show_indicators()
{
	return !(IsZoomed() && ZoomTexture());
}

float CWeapon::GetConditionToShow() const
{
	return (GetCondition()); //powf(GetCondition(),4.0f));
}

BOOL CWeapon::ParentMayHaveAimBullet()
{
	CObject* O = H_Parent();
	CEntityAlive* EA = smart_cast<CEntityAlive*>(O);
	return EA->cast_actor() != 0;
}

extern u32 hud_adj_mode;

void CWeapon::debug_draw_firedeps()
{
#ifdef DEBUG
    if(hud_adj_mode==5||hud_adj_mode==6||hud_adj_mode==7)
    {
        CDebugRenderer			&render = Level().debug_renderer();

        if(hud_adj_mode==5)
            render.draw_aabb(get_LastFP(),	0.005f,0.005f,0.005f,D3DCOLOR_XRGB(255,0,0));

        if(hud_adj_mode==6)
            render.draw_aabb(get_LastFP2(),	0.005f,0.005f,0.005f,D3DCOLOR_XRGB(0,0,255));

        if(hud_adj_mode==7)
            render.draw_aabb(get_LastSP(),		0.005f,0.005f,0.005f,D3DCOLOR_XRGB(0,255,0));
    }
#endif // DEBUG
}

const float& CWeapon::hit_probability() const
{
	VERIFY((g_SingleGameDifficulty >= egdNovice) && (g_SingleGameDifficulty <= egdMaster));
	return (m_hit_probability[egdNovice]);
}

void CWeapon::OnStateSwitch(u32 S, u32 oldState)
{
	inherited::OnStateSwitch(S, oldState);
	m_BriefInfo_CalcFrame = 0;

	// NPC reload edges for Lua (npc_on_weapon_reload_start / _stop). Actor reloads already surface
	// through the actor binder callback (actor_on_weapon_reload); a stalker's reload was observable
	// only by polling get_state() == eReload per tick. Fired here because every weapon type converges
	// on CWeapon::OnStateSwitch - the tri-state shotgun path skips CWeaponMagazined's override for
	// S == eReload. Best-effort stop edge: a weapon detached mid-reload (death, drop) loses its
	// stalker parent and fires nothing - get_state() stays the authoritative read.
	if (S != oldState && (S == eReload || oldState == eReload))
	{
		CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(H_Parent());
		if (stalker)
		{
			::luabind::functor<void> funct;
			LPCSTR fname = (S == eReload)
				? "_G.CAI_Stalker__OnWeaponReloadStart"
				: "_G.CAI_Stalker__OnWeaponReloadStop";
			if (ai().script_engine().functor(fname, funct))
				funct(stalker->lua_game_object(), lua_game_object());
		}
	}

	if (GetState() == eReload)
	{
		if (iAmmoElapsed == 0) //Swartz: re-written to use reload empty DOF
		{
			if (H_Parent() == Level().CurrentEntity() && !fsimilar(m_zoom_params.m_ReloadEmptyDof.w, -1.0f))
			{
				CActor* current_actor = smart_cast<CActor*>(H_Parent());
				if (current_actor)
					current_actor->Cameras().AddCamEffector(xr_new<CEffectorDOF>(m_zoom_params.m_ReloadEmptyDof));
			}
		}
		else
		{
			if (H_Parent() == Level().CurrentEntity() && !fsimilar(m_zoom_params.m_ReloadDof.w, -1.0f))
			{
				CActor* current_actor = smart_cast<CActor*>(H_Parent());
				if (current_actor)
					current_actor->Cameras().AddCamEffector(xr_new<CEffectorDOF>(m_zoom_params.m_ReloadDof));
			}
		}
	}

	if (ParentIsActor())
		if (CActor* parent_actor = smart_cast<CActor*>(H_Parent()))
			if (parent_actor->inventory().ActiveItem() == this && GetState() != eIdle)
				if (CActor* actor = Actor())
					actor->set_safemode(false);
}

void CWeapon::OnAnimationEnd(u32 state)
{
	inherited::OnAnimationEnd(state);
}

u8 CWeapon::GetCurrentHudOffsetIdx()
{
	CActor* pActor = smart_cast<CActor*>(H_Parent());
	if (!pActor) return 0;

	if (m_bCanBeLowered && pActor->is_safemode())
		return 4;
	else if (!IsZoomed())
		return 0;
	else if (m_zoomtype == 1)
		return 3;
	else
		return 1;
	}

void CWeapon::render_hud_mode()
{
	RenderLight();
}

bool CWeapon::MovingAnimAllowedNow()
{
	return !IsZoomed() && !psDeviceFlags2.test(rsBlendMoveAnims);
}

bool CWeapon::IsHudModeNow()
{
	return GetHUDmode();
}

float CWeapon::GetMinScopeZoomFactor() const
{
	float delta, min_zoom_factor;
	float power = scope_radius > 0.0 ? scope_scrollpower : 1;
	if (zoomFlags.test(NEW_ZOOM)) {
		NewGetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, delta, min_zoom_factor, GetZoomFactor() * power, m_zoom_params.m_fMinBaseZoomFactor);
	}
	else {
		GetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, m_zoom_params.m_fMinBaseZoomFactor, delta, min_zoom_factor);
	}
	return min_zoom_factor;
}

void CWeapon::ZoomInc()
{
	if (!IsScopeAttached()) return;
	if (!m_zoom_params.m_bUseDynamicZoom) return;
	float delta, min_zoom_factor;
	float power = scope_radius > 0.0 ? scope_scrollpower : 1;

	if (zoomFlags.test(NEW_ZOOM)) {
		NewGetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, delta, min_zoom_factor, GetZoomFactor() * power, m_zoom_params.m_fMinBaseZoomFactor);
	} else {
		GetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, m_zoom_params.m_fMinBaseZoomFactor, delta, min_zoom_factor);
	}

	float f = GetZoomFactor() * power - delta;
	if (useNewZoomDeltaAlgorithm)
		f = GetZoomFactor() * power * delta;

	clamp(f, m_zoom_params.m_fScopeZoomFactor * power, min_zoom_factor);
	SetZoomFactor(f / power);

	m_fRTZoomFactor = GetZoomFactor() * power;
}

void CWeapon::ZoomDec()
{
	if (!IsScopeAttached()) return;
	if (!m_zoom_params.m_bUseDynamicZoom) return;
	float delta, min_zoom_factor;
	float power = scope_radius > 0.0 ? scope_scrollpower : 1;

	if (zoomFlags.test(NEW_ZOOM)) {
		NewGetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, delta, min_zoom_factor, GetZoomFactor() * power, m_zoom_params.m_fMinBaseZoomFactor);
	} else {
		GetZoomData(m_zoom_params.m_fScopeZoomFactor * power, m_zoom_params.m_fZoomStepCount, m_zoom_params.m_fMinBaseZoomFactor, delta, min_zoom_factor);
	}

	float f = GetZoomFactor() * power + delta;
	if (useNewZoomDeltaAlgorithm)
		f = GetZoomFactor() * power / std::max(delta, 0.001f);

	clamp(f, m_zoom_params.m_fScopeZoomFactor * power, min_zoom_factor);
	SetZoomFactor(f / power);
	
	m_fRTZoomFactor = GetZoomFactor() * power;
}

u32 CWeapon::Cost() const
{
	u32 res = CInventoryItem::Cost();
	if (IsGrenadeLauncherAttached() && GetGrenadeLauncherName().size())
	{
		res += pSettings->r_u32(GetGrenadeLauncherName(), "cost");
	}
	if (IsScopeAttached() && m_scopes.size())
	{
		res += pSettings->r_u32(GetScopeName(), "cost");
	}
	if (IsSilencerAttached() && GetSilencerName().size())
	{
		res += pSettings->r_u32(GetSilencerName(), "cost");
	}

	if (iAmmoElapsed)
	{
		float w = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "cost");
		float bs = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "box_size");

		res += iFloor(w * (iAmmoElapsed / bs));
	}
	return res;
}

float CWeapon::GetSecondVPFov() const
{
	if (m_zoom_params.m_bUseDynamicZoom && IsSecondVPZoomPresent())
		return (m_fRTZoomFactor / 100.f) * g_fov;

	return GetSecondVPZoomFactor() * g_fov;
}

void CWeapon::UpdateSecondVP()
{
	if (!owns_view_effects(this)) return;
	if (!(ParentIsActor() && (m_pInventory != NULL) && (m_pInventory->ActiveItem() == this)))
		return;

	CActor* pActor = smart_cast<CActor*>(H_Parent());
	Device.m_SecondViewport.SetSVPActive(m_zoomtype == 0 && pActor->cam_Active() == pActor->cam_FirstEye() && IsSecondVPZoomPresent() && m_zoom_params.m_fZoomRotationFactor > 0.05f);
}

Fmatrix CWeapon::RayTransform()
{
	attachable_hud_item* hi = HudItemData();
	hud_item_measures& measures = hi->m_measures;

	Fmatrix matrix;

	if (GetHUDmode())
	{
		// If we're in first-person, use the HUD item transform
		matrix = hi->m_item_transform;
		matrix.mulB_43(hi->m_model->LL_GetTransform(measures.m_fire_bone));
		matrix.mulB_43(Fmatrix().translate(measures.m_fire_point_offset));
	}
	else
	{
		// If we're in third-person, use the world item transform
		matrix = XFORM();

		if (psActorFlags.test(AF_FIREDIR_THIRD_PERSON))
		{
			// If firedir is enabled, override the barrel orientation with the HUD equivalent
			Fmatrix hud_rot = hi->m_item_transform;

			float h, p, b;
			hud_rot.getHPB(h, p, b);

			float _h, _p;
			matrix.getHPB(_h, _p, b);

			Fvector pos = matrix.c;
			matrix.setHPB(h, p, b);
			matrix.c = pos;
		}
		else {
			// Otherwise, transform it by the hands' HUD orientation
			// to account for Lua-side free aim hackery
			Fmatrix hud_rot = hi->m_parent->m_transform;
			hud_rot.mulA_43(Device.mView);
			hud_rot.c = Fvector();
			matrix.mulB_43(hud_rot);
		}

		// Offset by the world-space fire point
		matrix.mulB_43(Fmatrix().translate(vLoadedFirePoint));
	}

	ApplyAimModifiers(matrix);

	return matrix;
}

// v2v3v4: fix ctd when zooming into about to be destroyed object with detector scopes
void CWeapon::net_Relcase(CObject* object)
{
	CHudItem::net_Relcase(object);

	if (!m_zoom_params.m_pVision)
		return;

	m_zoom_params.m_pVision->remove_links(object);
}

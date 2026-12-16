#pragma once

//#if 0

#include "entity.h"
//#include "../xrphysics/PHDynamicData.h"
#include "../xrphysics/PhysicsShell.h"
#include "../xrphysics/phupdateobject.h"
#include "script_entity.h"
#include "CarLights.h"
//#include "phobject.h"
#include "holder_custom.h"
#include "PHSkeleton.h"
#include "DamagableItem.h"
#include "phcollisiondamagereceiver.h"
#include "CarDamageParticles.h"
#include "xrserver_objects_alife.h"
#include "CarDamageParticles.h"
#include "hit_immunity.h"
#include "Explosive.h"
#include "PHDestroyable.h"
#include "DelayedActionFuse.h"
// refs
class ENGINE_API CBoneInstance;
class CActor;
class CInventory;
class CSE_PHSkeleton;
class CCarWeapon;
class CBlend;
struct dxGeomUserData;
struct dSurfaceParameters;
// defs

#ifdef DEBUG
	#include "../xrEngine/StatGraph.h"
	#include "PHDebug.h"
#endif

#ifdef CAR_NEW
#include "CarDrone.h"
#endif

class CScriptEntityAction;
class car_memory;

class CCar :
	public CEntity,
	public CScriptEntity,
	public CPHUpdateObject,
	public CHolderCustom,
	public CPHSkeleton,
	public CDamagableItem,
	public CPHDestroyable,
	public CPHCollisionDamageReceiver,
	public CHitImmunity,
	public CExplosive,
	public CDelayedActionFuse
{
private:
	collide::rq_results RQR;

#ifdef DEBUG
	CFunctionGraph 					m_dbg_power_rpm			;
	CFunctionGraph 					m_dbg_torque_rpm		;
	CStatGraph	   					*m_dbg_dynamic_plot		;
	bool							b_plots					;
	float _stdcall			TorqueRpmFun		(float rpm)		{return Parabola(rpm)/rpm;}
	void 					InitDebug			()				;
	void 					DbgSheduleUpdate	()				;
	void 					DbgUbdateCl			()				;
	void 					DbgCreatePlots		()				;
	void 					DBgClearPlots		()				;
#endif
	////////////////////////////////////////////////////////////////////	
	Flags16 async_calls;
	static const u16 cAsCallsnum = 3;

	enum EAsyncCalls
	{
		ascSndTransmission = 1 << 0,
		ascSndStall = 1 << 1,
		ascExhoustStop = 1 << 2,
		ascLast = 1 << cAsCallsnum
	};

	void ASCUpdate();
	void ASCUpdate(EAsyncCalls c);
	void AscCall(EAsyncCalls c);
	////////////////////////////////////////////////////////////////////////////////////////
	virtual bool CanRemoveObject();
	////////////////////////////////////////////////////////////////////////
	static BONE_P_MAP bone_map; //interface for PhysicsShell
	static void ActorObstacleCallback(bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1,
	                                  SGameMtl* material_2);
	virtual void PhDataUpdate(float step);
	virtual void PhTune(float step);
	/////////////////////////////////////////////////////////////////////////
	virtual void ApplyDamage(u16 level);
	virtual float Health() { return GetfHealth(); }
	virtual void ChangeCondition(float fDeltaCondition);

	virtual void StartTimerEffects()
	{
	};
	//////////////////////////////////////////////////////////////////////////////////////////////////////////////
	virtual CPhysicsShellHolder* PPhysicsShellHolder() { return static_cast<CPhysicsShellHolder*>(this); }
	virtual ICollisionDamageReceiver* PHCollisionDamageReceiver() { return this; }

	////////////////////////////////////////////////////////////////////////
	CCarDamageParticles m_damage_particles;
	///////////////////////////////////////////////////////////////////////
protected:
	enum ECarCamType
	{
		ectFirst = 0,
		ectChase,
		ectFree
	};

public:


	bool rsp, lsp, fwp, bkp, brp;
	Fmatrix m_root_transform;
	Fvector m_exit_position;

	enum eStateDrive
	{
		drive,
		neutral
	};

	eStateDrive e_state_drive;

	enum eStateSteer
	{
		right,
		idle,
		left
	};

	eStateSteer e_state_steer;

	bool b_wheels_limited;
	bool b_engine_on;
	bool b_clutch;
	bool b_starting;
	bool b_stalling;
	bool b_breaks;
	bool b_transmission_switching;

	u32 m_dwStartTime;
	float m_fuel;
	float m_fuel_tank;
	float m_fuel_consumption;
	u16 m_driver_anim_type;

	float m_break_start;
	float m_break_time;
	float m_breaks_to_back_rate;
	float m_power_neutral_factor; //multiplier for power when accelerator is not pressed (0-1,0.25)
	bool b_exploded;

	struct SWheel :
		public CDamagableHealthItem
	{
		typedef CDamagableHealthItem inherited;
		u16 bone_id;
		bool inited;
		float radius;
		CPhysicsJoint* joint;
		CCar* car;

		struct SWheelCollisionParams
		{
			float spring_factor;
			float damping_factor;
			float mu_factor;
			float base_mu_factor;
			SWheelCollisionParams();
		} collision_params;

		IC static void applywheelCollisionParams(const dxGeomUserData* ud, bool& do_colide, dContact& c,
		                                         SGameMtl* material_1, SGameMtl* material_2);
		static void WheellCollisionCallback(bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1,
		                                    SGameMtl* material_2);

		void Init(); //asumptions: bone_map is 1. ini parsed 2. filled in 3. bone_id is set 
		void Load(LPCSTR section);
		void RestoreNetState(const CSE_ALifeCar::SWheelState& a_state);
		void SaveNetState(NET_Packet& P);
		void ApplyDriveAxisVel(float vel);
		void ApplyDriveAxisTorque(float torque);
		void ApplyDriveAxisVelTorque(float vel, float torque);
		void ApplySteerAxisVel(float vel);
		void ApplySteerAxisTorque(float torque);
		void ApplySteerAxisVelTorque(float vel, float torque);
		void SetSteerLoLimit(float lo);
		void SetSteerHiLimit(float hi);
		void SetSteerLimits(float hi, float lo);

		virtual void ApplyDamage(u16 level);
		float GetWheelHealth() { return Health(); }

		SWheel(CCar* acar)
		{
			radius = 0.0f;
			bone_id = BI_NONE;
			car = acar;
			joint = NULL;
			inited = false;
		}
	};

	struct SWheelDrive
	{
		SWheel* pwheel;
		float pos_fvd;
		float gear_factor;
		void Init();
		void Drive();
		void Neutral();
		void UpdatePower();
		float ASpeed();

		void Load(LPCSTR /*section*/)
		{
		} ;
	};

	struct SWheelSteer
	{
		SWheel* pwheel;
		float pos_right;
		float lo_limit;
		float hi_limit;
		float steering_velocity;
		float steering_torque;
		bool limited; //zero limited for idle steering drive
		float GetSteerAngle();

		void Init();
		void SteerRight();
		void SteerLeft();
		void SteerIdle();
		void SteerTo(float k);
		void Limit();

		void Load(LPCSTR /*section*/)
		{
		} ;
	};

	struct SWheelBreak
	{
		SWheel* pwheel;
		float break_torque;
		float hand_break_torque;
		void Init();
		void Break(float k);
		void HandBreak();
		void Neutral();
		void Load(LPCSTR section);
	};

	struct SExhaust
	{
		u16 bone_id;
		Fmatrix transform;
		//Fvector				velocity;
		CParticlesObject* p_pgobject;
		CPhysicsElement* pelement;
		CCar* pcar;
		void Init();
		void Play();
		void Stop();
		void Update();
		void Clear();

		SExhaust(CCar* acar)
		{
			bone_id = BI_NONE;
			pcar = acar;
			p_pgobject = NULL;
			pelement = NULL;
		}

		~SExhaust();
	};

	struct SDoor;

	struct SDoor :
		public CDamagableHealthItem
	{
		typedef CDamagableHealthItem inherited;
		u16 bone_id;
		CCar* pcar;
		bool update;
		CPhysicsJoint* joint;
		float torque;
		float a_vel;
		float pos_open;
		float opened_angle;
		float closed_angle;
		u32 open_time;

		struct SDoorway
		{
			Fvector2 door_plane_ext;
			_vector2<int> door_plane_axes;
			SDoor* door;
			SDoorway();
			void SPass();
			void Init(SDoor* adoor);
			void Trace(const Fvector& point, const Fvector& dir);
		};

		Fvector2 door_plane_ext;
		_vector2<int> door_plane_axes;
		Fvector door_dir_in_door;
		Fmatrix closed_door_form_in_object;
		void Use();
		void Switch();
		void Init();
		void Open();
		void Close();
		void Break();
		virtual void ApplyDamage(u16 level);
		void Update();
		float GetAngle();
		bool CanEnter(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos);
		bool IsInArea(const Fvector& pos, const Fvector& dir);
		bool IsFront(const Fvector& pos, const Fvector& dir);
		bool CanExit(const Fvector& pos, const Fvector& dir);
		bool TestPass(const Fvector& pos, const Fvector& dir);
		//bool TestPass1(const Fvector& pos,const Fvector& dir);
		void GetExitPosition(Fvector& pos);
		void ApplyOpenTorque();
		void ApplyTorque(float atorque, float aa_vel);
		void ApplyCloseTorque();
		void NeutralTorque(float atorque);
		void ClosingToClosed();
		void ClosedToOpening();
		void PlaceInUpdate();
		void RemoveFromUpdate();
		void SaveNetState(NET_Packet& P);
		void RestoreNetState(const CSE_ALifeCar::SDoorState& a_state);
		void SetDefaultNetState();

		enum eState
		{
			opening,
			closing,
			opened,
			closed,
			broken
		};

		eState state;

		SDoor(CCar* acar)
		{
			update = false;
			pos_open = 0.0f;
			opened_angle = 0.0f;
			closed_angle = 0.0f;
			open_time = 0;
			bone_id = BI_NONE;
			pcar = acar;
			joint = NULL;
			state = closed;
			torque = 500.f;
			a_vel = M_PI;
		}
	};

	struct SCarSound
	{
		ref_sound snd_engine;
		ref_sound snd_engine_start;
		ref_sound snd_engine_stop;
		ref_sound snd_transmission;

		enum ESoundState
		{
			sndOff,
			sndStalling,
			sndStoping,
			sndStarting,
			sndDrive
		} eCarSound;

		void Update();
		void UpdateStarting();
		void UpdateStoping();
		void UpdateStalling();
		void UpdateDrive();
		void SwitchState(ESoundState new_state);
		void SetSoundPosition(ref_sound& snd);
		void SwitchOff();
		void SwitchOn();
		void Init();
		void Destroy();
		void Start();
		void Stop();
		void Stall();
		void Drive();
		void TransmissionSwitch();

		SCarSound(CCar* car);
		~SCarSound();
		Fvector relative_pos;
		float volume;
		u32 engine_start_delay; //snd_engine starts after engine_start_delay ms by snd_engine_start
		u32 time_state_start;
		CCar* pcar;
	} * m_car_sound;

private:
	typedef CEntity inherited;
private:
	CCarWeapon* m_car_weapon;
	float m_steer_angle;
	bool m_repairing;
	u16 m_bone_steer;
	CCameraBase* camera[3];
	CCameraBase* active_camera;

	Fvector m_camera_position;

	////////////////////////////////////////////////////
	friend struct SWheel;
	friend struct SDoor;

	xr_map<u16, SWheel> m_wheels_map;
	xr_vector<SWheelDrive> m_driving_wheels;
	xr_vector<SWheelSteer> m_steering_wheels;
	xr_vector<SWheelBreak> m_breaking_wheels;
	xr_vector<SExhaust> m_exhausts;
	shared_str m_exhaust_particles;
	xr_map<u16, SDoor> m_doors;
	xr_vector<SDoor*> m_doors_update;
	xr_vector<Fvector> m_gear_ratious;
	xr_vector<Fmatrix> m_sits_transforms; // m_sits_transforms[0] - driver_place
	float m_current_gear_ratio;

	/////////////////////////////////////////////////////////////
	bool b_auto_switch_transmission;

	/////////////////////////////////////////////////////////////
	float m_doors_torque_factor;
	/////////////////////////////////////////////////////////////

	float m_max_power; //best rpm
	float m_power_increment_factor;
	float m_power_decrement_factor;
	float m_rpm_increment_factor;
	float m_rpm_decrement_factor;
	/////////////////////porabola
	float m_a, m_b, m_c;

	float m_current_engine_power;
	float m_current_rpm;

	float m_axle_friction;

	float m_fSaveMaxRPM;
	float m_max_rpm;
	float m_min_rpm;
	float m_power_rpm; //max power
	float m_torque_rpm; //max torque


	float m_steering_speed;
	float m_ref_radius;
	bool m_speed_governed;
	float m_target_speed;
	float m_throttle;
	size_t m_current_transmission_num;
	///////////////////////////////////////////////////
	CCarLights m_lights;
	////////////////////////////////////////////////////
	/////////////////////////////////////////////////
	void InitParabola();
	float _stdcall Parabola(float rpm);
	//float GetSteerAngle();
	void LimitWheels();
	void Drive();
	void Starter();
	void StartEngine();
	void StopEngine();
	void Stall();
	void Clutch();
	void Unclutch();
	void SwitchEngine();
	void NeutralDrive();
	void UpdatePower();
	void ReleasePedals();
	void ResetKeys();

	////////////////////////////////////////////////////////////////////////////
	float RefWheelMaxSpeed();
	float EngineCurTorque();
	float RefWheelCurTorque();
	float EnginePower();
	float EngineDriveSpeed();
	float DriveWheelsMeanAngleRate();
	IC float EngineRpmFromWheels() { return _abs(DriveWheelsMeanAngleRate() * m_current_gear_ratio); }
	/////////////////////////////////////////////////////////////////////////	
	void SteerRight();
	void SteerLeft();
	void SteerIdle();
	void Transmission(size_t num);
	void CircleSwitchTransmission();
	void TransmissionUp();
	void TransmissionDown();
	IC size_t CurrentTransmission() { return m_current_transmission_num; }
	void PressRight();
	void PressLeft();
	void PressForward();
	void PressBack();
	void PressBreaks();

	void ReleaseRight();
	void ReleaseLeft();
	void ReleaseForward();
	void ReleaseBack();
	void ReleaseBreaks();
	void Revert();
	float EffectiveGravity();
	float AntiGravityAccel();
	float GravityFactorImpulse();
	void StartBreaking();
	void StopBreaking();
	void UpdateBack();

	void HandBreak();
	void ReleaseHandBreak();
	void DriveForward();
	void DriveBack();
	void ParseDefinitions();
	void CreateSkeleton(CSE_Abstract* po); //creates m_pPhysicsShell
	void Init();

	void PlayExhausts();
	void StopExhausts();
	void UpdateExhausts();
	void ClearExhausts();
	void UpdateFuel(float time_delta);
	float AddFuel(float ammount); //ammount - fuel to load, ret - fuel loaded
	void CarExplode();
	/************************************************** added by Ray Twitty (aka Shadows) START **************************************************/
	//Alundaio
#ifdef ENABLE_CAR
	float GetfFuel();
	void SetfFuel(float fuel);
	float GetfFuelTank();
	void SetfFuelTank(float fuel_tank);
	float GetfFuelConsumption();
	void SetfFuelConsumption(float fuel_consumption);
	void ChangefFuel(float fuel);
	void ChangefHealth(float health);

	void PlayDamageParticles()
	{
		m_damage_particles.Play1(this);
		m_damage_particles.Play2(this);
	}

	void StopDamageParticles()
	{
		m_damage_particles.Stop1(this);
		m_damage_particles.Stop2(this);
	}

	bool isActiveEngine();
	float GetRPM() { return m_current_rpm; }
	void SetRPM(float val) { m_current_rpm = val; }
#endif
	//-Alundaio
	/*************************************************** added by Ray Twitty (aka Shadows) END ***************************************************/
	////////////////////////////////////////////		////////

	void OnCameraChange(int type);


	bool HUDview() { return IsFocused(); }

	static void _BCL cb_Steer(CBoneInstance* B);
	virtual void Hit(SHit* pHDS);
	virtual void Die(CObject* who);
	virtual void PHHit(SHit& H);
	bool WheelHit(float P, s16 element, ALife::EHitType hit_type);
	bool DoorHit(float P, s16 element, ALife::EHitType hit_type);
public:
	// Lost Zone multiplayer (netcoop_vehicles.inc, doc 100). The server drives
	// the car with the driver's keys; a client's replica only shows it.
	enum
	{
		netcoop_key_forward = 1,
		netcoop_key_back = 2,
		netcoop_key_left = 4,
		netcoop_key_right = 8,
		netcoop_key_handbrake = 16,
		// Helicopters (doc 137): Space (the handbrake bit) raises the collective,
		// crouch lowers it, Q/E are the pedals; W/S/A/D the cyclic.
		netcoop_key_down = 32,
		netcoop_key_yaw_left = 64,
		netcoop_key_yaw_right = 128,
	};
	u8 m_netcoop_keys = 0; // server: the driver's held keys
	bool m_netcoop_parking = false;
	u32 m_netcoop_shift_at = 0;
	bool netcoop_manual_controls() const;
	void netcoop_shift(bool up);
	bool netcoop_parking_brake() const { return m_netcoop_parking || brp; }
	float m_netcoop_low_rpm_seconds = 0.f;
	bool m_netcoop_lights = false;
	u8 m_netcoop_aux_lights = 0;
	u8 netcoop_aux_lights();
	float m_netcoop_rpm = 0.f; // client replica: from the server
	float m_netcoop_steer = 0.f;
	float m_netcoop_speed_kmh = 0.f;
	float m_netcoop_fuel_frac = 1.f;
	float m_netcoop_temp = 0.f;
	u16 m_netcoop_gear_idx = 0;
	bool m_netcoop_totalled = false; // 0% HP from bullets/crashes: dead hulk, unrepairable, no explosion
	struct SDashboard
	{
		bool has_gauges = false;
		u16 bone_speed = BI_NONE;
		u16 bone_tacho = BI_NONE;
		u16 bone_fuel = BI_NONE;
		u16 bone_temp = BI_NONE;
		u16 bone_gear = BI_NONE;
		float speed_min = 0.f, speed_max = 180.f, speed_factor = 1.f, speed_offset = 0.f;
		float tacho_min = 0.f, tacho_factor = 1.f;
		float fuel_angle = 1.5f, fuel_offset = 0.f;
		float temp_angle = 1.2f;
		float gear_park_x = 0.f, gear_drive_x = 0.25f, gear_rev_x = -0.25f;
		float gear_left = -0.2f, gear_mid = 0.f, gear_right = 0.2f;
	} m_dashboard;
	void netcoop_dashboard_init(IKinematics* K, CInifile* ini);
	void netcoop_dashboard_clear(IKinematics* K);
	bool netcoop_has_dashboard() const { return m_dashboard.has_gauges; }
	bool netcoop_totalled() const { return m_netcoop_totalled; }
	bool netcoop_repair(float health_add, bool fix_parts);
	void netcoop_replica_hud(float speed_kmh, float fuel_frac, u16 gear_idx);
	static void cb_Speedometer(CBoneInstance* B);
	static void cb_Tachometer(CBoneInstance* B);
	static void cb_Fuel(CBoneInstance* B);
	static void cb_Temp(CBoneInstance* B);
	static void cb_Gear(CBoneInstance* B);
	void netcoop_drive(u8 keys); // server
	void netcoop_engage(bool driver); // server: a driver sat down / left
	void netcoop_toggle(u8 what); // server: 0 engine, 1 head lights
	void netcoop_replica_state(bool engine, bool lights, float rpm, float steer); // client
	bool netcoop_engine_on() const { return b_engine_on; }
	float netcoop_rpm() const { return m_current_rpm; }
	float netcoop_steer() const { return m_steer_angle; }
	u16 netcoop_steer_bone() const { return m_bone_steer; } // the steering wheel (BI_NONE: none)
	bool netcoop_destroyed() { return b_exploded || CPHDestroyable::Destroyed(); }
	const Fvector& netcoop_camera_position() const { return m_camera_position; }
	float netcoop_fuel() const { return m_fuel; }
	float netcoop_fuel_capacity() const {return m_fuel_tank;}
	u16 netcoop_gear() const {return u16(m_current_transmission_num);}
	u64 netcoop_broken_glass();
	u16 netcoop_door_bone(u16 hit);
	void netcoop_glass_state(u64 mask);
	void netcoop_set_fuel(float fuel) { m_fuel = fuel; }
	// Helicopters (doc 137): a car section with netcoop_heli = true flies.
	// The server applies rotor lift and rate-commanded cyclic/pedal torques to
	// the physics body; seats, replication and passages are the car's.
	struct NetcoopHeli
	{
		bool on = false;
		float collective = 0.f, rotor = 0.f; // 0..1
		float tail_health = 1.f; // 0..1 tail rotor integrity (damage causes anti-torque yaw spin)
		bool auto_collective = true, auto_level = true;
		float manual_collective = 0.f, ground_clearance = 0.f, gear_clearance = 0.95f;
		Fvector wind = {0.f,0.f,0.f};
		float rain = 0.f;
		u32 weather_probe = 0;
		u32 diagnostic_at = 0;
		struct Gear {u16 bone=BI_NONE;CODEGeom* geom=nullptr;Fmatrix rest;Fvector travel,model_travel,pivot,model_pivot,axis,model_axis;float angle=0.f;};
		Gear gears[3];
        // The extra bones are rigid visual links, never additional ODE bodies.
        struct Link {
            u16 door=BI_NONE, sleeve=BI_NONE, piston=BI_NONE;
            Fvector hinge{}, upper{}, axle{};
        } links[2];
        bool articulated=false, sample_received=false;
        float sample_position=1.f;
		bool gear_supported=false, gear_down=true, airborne=false;
		float gear_position=1.f, recent_sink=0.f;
		float lift_ratio = 1.4f; // full collective at full rotor: lift / weight
		// W/S and A/D hold a pitch / bank angle (released: level); Q/E turn.
		float max_pitch = 0.35f, max_roll = 0.45f; // rad
		float attitude_gain = 2.f; // rad/s of turn per rad of angle error
		float pitch_rate = 0.8f, roll_rate = 1.1f, yaw_rate = 1.f; // rad/s, the most
		float bank_turn = 0.8f; // banked forward flight turns the nose (rad/s per rad)
		float rate_gain = 12.f; // torque per kg per rad/s of rate error
		float drag = 2.f; // N per kg per (m/s)^2, times 1e-3
		float vertical_damping = 0.6f; // N per kg per m/s of climb or sink
		float ground_effect = 0.15f, rotor_diameter = 14.5f;
		float spool_up = 0.25f, spool_down = 0.12f, collective_rate = 1.5f;
		float climb_rate = 8.f, sink_rate = 5.f; // m/s with Space / Ctrl held
		float climb_gain = 1.5f; // collective per (m/s / g) of climb error
		bool rotor_anim = false; // the model's "idle" (the rotors) runs with the rotor
		bool pilot = false; // someone sits in the pilot's seat
		float crash_speed = 12.f; // m/s lost at once (an impact): the helicopter explodes
		float recent_speed = 0.f; // the highest speed of the last moments
		bool crashed = false;
		u32 crash_armed = 0; // Device time from which an impact counts (not the spawn settling)
		float rotor_anim_speed = 1.f; // "idle" speed at full rotor
		u32 ground_probe = 0;
		float ground_height = 100.f;
	} m_netcoop_heli;
	bool netcoop_is_heli() const { return m_netcoop_heli.on; }
	void netcoop_heli_load();
	void netcoop_heli_apply_com();
	void netcoop_heli_weather();
	void netcoop_heli_gear_step(float dt);
    void netcoop_heli_apply_gear(float position);
    void netcoop_heli_sample_step(float dt);
	void netcoop_heli_toggle_gear();
	static void netcoop_heli_gear_bone(CBoneInstance* bone);
	bool netcoop_heli_gear_moving() const {
        return m_netcoop_heli.gear_supported && m_netcoop_heli.gear_position!=(m_netcoop_heli.gear_down ? 1.f:0.f);
    }
    bool netcoop_heli_gear_down() const {return m_netcoop_heli.gear_down;}
	float netcoop_heli_gear_position() const {return m_netcoop_heli.gear_position;}
	void netcoop_heli_gear_replica(bool down,float position);
	void netcoop_heli_step(float dt); // server physics step
	void netcoop_heli_rotors(); // all sides: the rotor animation runs with the rotor speed
	void netcoop_heli_rotor_speed(float speed); // every blend of the model
	void netcoop_heli_crash(); // server: an impact destroys the helicopter
public:
	virtual bool allowWeapon() const { return true; };
	virtual bool HUDView() const;
	virtual Fvector ExitPosition();
	virtual Fvector ExitVelocity();
	void GetVelocity(Fvector& vel) { m_pPhysicsShell->get_LinearVel(vel); }
	void cam_Update(float dt, float fov);
	void detach_Actor();
	bool attach_Actor(CGameObject* actor);
	bool is_Door(u16 id, xr_map<u16, SDoor>::iterator& i);
	bool is_Door(u16 id);
	bool DoorOpen(u16 id);
	bool DoorClose(u16 id);
	bool DoorUse(u16 id);
	bool DoorSwitch(u16 id);
	u16 netcoop_nearest_entry_door(const Fvector& local);
	bool Enter(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos);
	bool Exit(const Fvector& pos, const Fvector& dir);
	bool Use(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos);
	u16 DriverAnimationType();
	// Core events
	virtual DLL_Pure* _construct();
	virtual void Load(LPCSTR section);
	virtual BOOL net_Spawn(CSE_Abstract* DC);
	virtual void net_Destroy();
	virtual void UpdateCL();
	virtual void UpdateEx(float fov); //called by owner

	virtual void shedule_Update(u32 dt);
	virtual void renderable_Render();
	virtual bool bfAssignMovement(CScriptEntityAction* tpEntityAction);
	virtual bool bfAssignObject(CScriptEntityAction* tpEntityAction);

	// Network
	virtual void net_Export(NET_Packet& P); // export to server
	virtual void net_Import(NET_Packet& P); // import from server
	virtual BOOL net_Relevant() { return getLocal(); }; // relevant for export to server
	virtual BOOL UsedAI_Locations();
	virtual void net_Relcase(CObject* O);
	// Input
	virtual void OnMouseMove(int x, int y);
	virtual void OnKeyboardPress(int dik);
	virtual void OnKeyboardRelease(int dik);
	virtual void OnKeyboardHold(int dik);
	virtual void vfProcessInputKey(int iCommand, bool bPressed);
	virtual void OnEvent(NET_Packet& P, u16 type);
	virtual void OnAfterExplosion();
	virtual void OnBeforeExplosion();
	virtual void HideExplosive();
	virtual void GetRayExplosionSourcePos(Fvector& pos);

	virtual void ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos)
	{
	};
	virtual void ResetScriptData(void* P = 0);

	virtual void Action(u16 id, u32 flags);
	virtual void SetParam(int id, Fvector2 val);
	virtual void SetParam(int id, Fvector val);
	bool HasWeapon();
	bool WpnCanHit();
	float FireDirDiff();
	bool isObjectVisible(CScriptGameObject* O);
	Fvector CurrentVel();
	float GetSpeed();
	void SetTargetSpeed(float mps);
	void ClearTargetSpeed();
	void SetThrottle(float k);
	void SetSteer(float k);
	// wheel-ground friction multiplier (SWheelCollisionParams::mu_factor)
	float GetWheelFriction();
	void SetWheelFriction(float mu_factor);
	bool IsSpeedGoverned() const { return m_speed_governed; }
	float ThrottleFactor() const { return m_throttle; }
	float DriveRefSpeed();
	virtual float GetfHealth() const { return CEntity::GetfHealth(); };
	virtual float SetfHealth(float value) { return CEntity::SetfHealth(value); };

	// Hits
	virtual void HitSignal(float /**HitAmount/**/, Fvector& /**local_dir/**/, CObject* /**who/**/, s16 /**element/**/)
	{
	};

	virtual void HitImpulse(float /**amount/**/, Fvector& /**vWorldDir/**/, Fvector& /**vLocalDir/**/)
	{
	};

	virtual void g_fireParams(const CHudItem* /**pHudItem/**/, Fvector& /**P/**/, Fvector& /**D/**/)
	{
	};
	virtual u16 Initiator();
	// HUD
	virtual void OnHUDDraw(CCustomHUD* hud);

	CCameraBase* Camera() { return active_camera; }
	void SetExplodeTime(u32 et);
	u32 ExplodeTime();
	// Inventory for the car	
	CInventory* GetInventory() { return inventory; }
	void VisualUpdate(float fov = 90.0f);

protected:
	virtual void SpawnInitPhysics(CSE_Abstract* D);
	virtual void net_Save(NET_Packet& P);
	virtual BOOL net_SaveRelevant();
	void SaveNetState(NET_Packet& P);
	virtual void RestoreNetState(CSE_PHSkeleton* po);
	void SetDefaultNetState(CSE_PHSkeleton* po);

	virtual bool IsHudModeNow() { return false; };

public:
	CCar(void);
	virtual ~CCar(void);
	virtual BOOL AlwaysTheCrow();

public:
	virtual CEntity* cast_entity() { return this; }
private:
	template <class T>
	IC void fill_wheel_vector(LPCSTR S, xr_vector<T>& type_wheels);
	IC void fill_exhaust_vector(LPCSTR S, xr_vector<SExhaust>& exhausts);
	IC void fill_doors_map(LPCSTR S, xr_map<u16, SDoor>& doors);

	//Inventory for the car
	CInventory* inventory;

	virtual void reinit();
	virtual void reload(LPCSTR section);
	virtual CGameObject* cast_game_object() { return this; }
	virtual CExplosive* cast_explosive() { return this; }
	virtual CPhysicsShellHolder* cast_physics_shell_holder() { return this; }
	virtual CParticlesPlayer* cast_particles_player() { return this; }
	virtual CScriptEntity* cast_script_entity() { return this; }
	virtual IDamageSource* cast_IDamageSource() { return this; }
	virtual CHolderCustom* cast_holder_custom() { return this; }

private:
	car_memory* m_memory;

#ifdef CAR_NEW
private:
	bool m_remote_control;

	u16 m_camera_bone_def;
	u16 m_camera_bone_aim;
	float m_zoom_factor_def;
	float m_zoom_factor_aim;
	bool m_zoom_status;
    float m_viewport_near;

    struct SScope
    {
        u16 camera_bone;
        float zoom_factor;
    };
    xr_vector<SScope> m_scopes;
    u16 m_scope_active;

	LPCSTR m_on_before_hit_callback;
	LPCSTR m_on_before_use_callback;
	LPCSTR m_on_before_engine_callback;

public:
    virtual bool is_ai_obstacle() const;
    void SetUseAction(LPCSTR txt);
    bool IsRemoteControl() { return m_remote_control; };
    bool IsCameraZoom() { return m_zoom_status; };
    u16 GetCameraBone();
    float GetZoomFactor();
    float GetViewportNear() { return m_viewport_near; };
    void SetViewportNear(float val) { m_viewport_near = val; };

    bool IsScopeEnable() { return m_scopes.size() > 0; };
    u16 GetScopeSize() { return m_scopes.size(); };
    u16 GetScopeActive() { return m_scope_active; };
    void SetScopeActive(u16 val);
    void ScopeOnMouseWheel(int direction);

/*----------------------------------------------------------------------------------------------------
    CCarDrone
----------------------------------------------------------------------------------------------------*/
private:
    CCarDrone* m_car_drone;
    void CCarDrone_OnKeyboardPress(int dik);
    void CCarDrone_OnKeyboardRelease(int dik);
    void CCarDrone_OnKeyboardHold(int dik);

public:
    CCarDrone* CarDrone() { return m_car_drone; };
    /* Find a way to export CCarDrone to LUA then obj:get_car():CarDrone():CCarDrone_function() instead of doing these. */
    float CCarDrone_GetPowerEfficiency();
    void CCarDrone_SetPowerEfficiency(int val);

/*----------------------------------------------------------------------------------------------------
    SVisualCamera
----------------------------------------------------------------------------------------------------*/
public:
    struct SVisualCamera
    {
        /* 
        A physical camera model on the vehicle.
        If used, camera will lock fixed on this "turret".
        Mouse movement will rotate this "turret" instead of camera.
        */
        CCar* m_car;
        CCar* Car() { return m_car; }

        bool m_enable;
        bool IsEnable() { return m_enable; }

        bool m_active;
        bool IsActive() { return m_active; }
        void Activate(bool val);
        bool m_snap;
        bool Snap() { return m_snap; }

        u16 m_rotate_x_bone;
        u16 m_rotate_y_bone;
        float m_rotate_x_speed;
        float m_rotate_y_speed;
        float m_tgt_x_rot;
        float m_tgt_y_rot;
        float m_cur_x_rot;
        float m_cur_y_rot;
        Fvector2 m_lim_x_rot;
        Fvector2 m_lim_y_rot;

        Fvector m_desire_ang;
        Fvector GetDesireAngle() { return m_desire_ang; }
        void SetDesireAngle(Fvector vec);

        SVisualCamera(CCar* obj);
        ~SVisualCamera();
        void VisualUpdate(float fov);
        void UpdateDir();
        void UpdateCam();

        static void _BCL BoneCallbackX(CBoneInstance* B);
        static void _BCL BoneCallbackY(CBoneInstance* B);
        void SetBoneCallbacks(bool val);
        bool attach_Actor(CGameObject* obj);
        void detach_Actor();
        void net_Spawn(CSE_Abstract* DC);
        void OnMouseMove(int x, int y);
    } m_visual_camera;
    Fvector VisualCamera_GetDesireAngle() { return m_visual_camera.GetDesireAngle(); }
    float VisualCamera_GetRotXCur() { return -m_visual_camera.m_cur_x_rot; }
    float VisualCamera_GetRotYCur() { return -m_visual_camera.m_cur_y_rot; }
#endif

public:
DECLARE_SCRIPT_REGISTER_FUNCTION
};

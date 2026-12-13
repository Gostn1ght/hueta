#include "common.h"
#include "skin.h"

struct ghost_vertex
{
	float4 position : SV_Position;
	float3 normal   : TEXCOORD0;
	float3 world    : TEXCOORD1;
	float2 uv       : TEXCOORD2;
};

ghost_vertex ghost_main(v_model vertex)
{
	ghost_vertex result;
	result.position = mul(m_WVP, vertex.P);
	result.world    = mul(m_W, vertex.P).xyz;
	result.normal   = mul((float3x3)m_W, vertex.N);
	result.uv       = vertex.tc;
	return result;
}

#ifdef SKIN_NONE
ghost_vertex main(v_model v) { return ghost_main(v); }
#endif
#ifdef SKIN_0
ghost_vertex main(v_model_skinned_0 v) { return ghost_main(skinning_0(v)); }
#endif
#ifdef SKIN_1
ghost_vertex main(v_model_skinned_1 v) { return ghost_main(skinning_1(v)); }
#endif
#ifdef SKIN_2
ghost_vertex main(v_model_skinned_2 v) { return ghost_main(skinning_2(v)); }
#endif
#ifdef SKIN_3
ghost_vertex main(v_model_skinned_3 v) { return ghost_main(skinning_3(v)); }
#endif
#ifdef SKIN_4
ghost_vertex main(v_model_skinned_4 v) { return ghost_main(skinning_4(v)); }
#endif

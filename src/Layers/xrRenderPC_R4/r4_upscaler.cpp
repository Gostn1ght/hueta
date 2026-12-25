#include "stdafx.h"
#include "r4_upscaler.h"
#include "../xrRender/xrRender_console.h"

CLZUpscaler& CLZUpscaler::Get()
{
	static CLZUpscaler instance;
	return instance;
}

static float halton(u32 index, u32 base)
{
	float f = 1.0f;
	float r = 0.0f;
	while (index > 0)
	{
		f /= float(base);
		r += f * float(index % base);
		index /= base;
	}
	return r;
}

static HMODULE try_load_dll(const char* const* names, size_t count, const char*& loaded_name)
{
	for (size_t i = 0; i < count; ++i)
	{
		if (HMODULE h = LoadLibraryA(names[i]))
		{
			loaded_name = names[i];
			return h;
		}
	}
	loaded_name = nullptr;
	return nullptr;
}

void CLZUpscaler::ProbeVendorDLLs()
{
	static const char* const kNvNames[] = { "nvngx_dlss.dll", "_nvngx.dll" };
	static const char* const kFsrNames[] = { "ffx_fsr2_api_dx11_x64.dll", "amd_fidelityfx_dx11.dll", "ffx_fsr2_x64.dll" };
	static const char* const kXessNames[] = { "libxess.dll", "libxess_dx11.dll" };

	const char* nv_name = nullptr;
	const char* fsr_name = nullptr;
	const char* xess_name = nullptr;

	m_hNvNgx = try_load_dll(kNvNames, sizeof(kNvNames) / sizeof(kNvNames[0]), nv_name);
	m_hAmdFsr = try_load_dll(kFsrNames, sizeof(kFsrNames) / sizeof(kFsrNames[0]), fsr_name);
	m_hIntelXess = try_load_dll(kXessNames, sizeof(kXessNames) / sizeof(kXessNames[0]), xess_name);

	Msg("[Lost Zone][Upscaler] DLL probe: DLSS/DLAA=%s, FSR=%s, XeSS=%s (DX11 CAS/EASU fallback always ready)",
		nv_name ? nv_name : "fallback",
		fsr_name ? fsr_name : "fallback",
		xess_name ? xess_name : "fallback");
}

void CLZUpscaler::Initialize()
{
	if (m_initialized)
		return;
	m_initialized = true;
	ProbeVendorDLLs();
}

void CLZUpscaler::Shutdown()
{
	if (!m_initialized)
		return;
	if (m_hNvNgx) { FreeLibrary(m_hNvNgx); m_hNvNgx = nullptr; }
	if (m_hAmdFsr) { FreeLibrary(m_hAmdFsr); m_hAmdFsr = nullptr; }
	if (m_hIntelXess) { FreeLibrary(m_hIntelXess); m_hIntelXess = nullptr; }
	m_initialized = false;
}

bool CLZUpscaler::IsActive() const
{
	return ps_r4_upscaler != LZ_UPSCALER_OFF;
}

float CLZUpscaler::GetRenderScale() const
{
	if (ps_r4_upscaler == LZ_UPSCALER_OFF || ps_r4_upscaler == LZ_UPSCALER_DLAA)
		return 1.0f;

	switch (ps_r4_upscaler_quality)
	{
	case LZ_UPQ_NATIVE:            return 1.00f;
	case LZ_UPQ_ULTRA_QUALITY:     return 0.77f;
	case LZ_UPQ_QUALITY:           return 0.67f;
	case LZ_UPQ_BALANCED:          return 0.58f;
	case LZ_UPQ_PERFORMANCE:       return 0.50f;
	case LZ_UPQ_ULTRA_PERFORMANCE: return 0.33f;
	default:                       return 0.67f;
	}
}

void CLZUpscaler::GetJitterOffset(u32 frame_index, float& out_x, float& out_y) const
{
	if (!IsActive())
	{
		out_x = 0.0f;
		out_y = 0.0f;
		return;
	}
	const u32 idx = (frame_index % 16u) + 1u;
	out_x = halton(idx, 2) - 0.5f;
	out_y = halton(idx, 3) - 0.5f;
}

bool CLZUpscaler::HasVendorDLL(ELZUpscalerMode mode) const
{
	switch (mode)
	{
	case LZ_UPSCALER_DLAA:
	case LZ_UPSCALER_DLSS: return m_hNvNgx != nullptr;
	case LZ_UPSCALER_FSR:  return m_hAmdFsr != nullptr;
	case LZ_UPSCALER_XESS: return m_hIntelXess != nullptr;
	default:               return false;
	}
}

LPCSTR CLZUpscaler::GetActiveBackendName() const
{
	switch (ps_r4_upscaler)
	{
	case LZ_UPSCALER_DLAA: return m_hNvNgx ? "NVIDIA DLAA (NGX)" : "DLAA (DX11 Fallback)";
	case LZ_UPSCALER_DLSS: return m_hNvNgx ? "NVIDIA DLSS (NGX)" : "DLSS (DX11 Fallback)";
	case LZ_UPSCALER_FSR:  return m_hAmdFsr ? "AMD FSR (FFX)" : "FSR (DX11 Fallback)";
	case LZ_UPSCALER_XESS: return m_hIntelXess ? "Intel XeSS" : "XeSS (DX11 Fallback)";
	default:               return "Off";
	}
}

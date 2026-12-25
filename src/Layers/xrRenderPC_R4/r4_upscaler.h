#pragma once

#include <d3d11.h>

// Lost Zone DX11 Upscaler Adapter
// Supports dynamic runtime loading of vendor DLLs (NVIDIA DLSS/DLAA via NGX,
// AMD FidelityFX FSR2, Intel XeSS) with zero proprietary build-time SDK
// dependencies, plus a built-in DX11 CAS/EASU sharpening & upscale pass.

enum ELZUpscalerMode : u32
{
	LZ_UPSCALER_OFF  = 0,
	LZ_UPSCALER_DLAA = 1,
	LZ_UPSCALER_DLSS = 2,
	LZ_UPSCALER_FSR  = 3,
	LZ_UPSCALER_XESS = 4,
};

enum ELZUpscalerQuality : u32
{
	LZ_UPQ_NATIVE            = 0, // 1.00x
	LZ_UPQ_ULTRA_QUALITY     = 1, // 0.77x
	LZ_UPQ_QUALITY           = 2, // 0.67x
	LZ_UPQ_BALANCED          = 3, // 0.58x
	LZ_UPQ_PERFORMANCE       = 4, // 0.50x
	LZ_UPQ_ULTRA_PERFORMANCE = 5, // 0.33x
};

class CRenderTarget;

class CLZUpscaler
{
public:
	static CLZUpscaler& Get();

	void Initialize();
	void Shutdown();

	bool IsActive() const;
	float GetRenderScale() const;
	void GetJitterOffset(u32 frame_index, float& out_x, float& out_y) const;
	LPCSTR GetActiveBackendName() const;

	bool HasVendorDLL(ELZUpscalerMode mode) const;

private:
	CLZUpscaler() = default;
	~CLZUpscaler() { Shutdown(); }

	void ProbeVendorDLLs();

	bool m_initialized = false;
	HMODULE m_hNvNgx = nullptr;
	HMODULE m_hAmdFsr = nullptr;
	HMODULE m_hIntelXess = nullptr;
};

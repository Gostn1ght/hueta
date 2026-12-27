#include "stdafx.h"

#include "dxApplicationRender.h"
#include "../../xrEngine/GameFont.h"

void draw_multiline_text(CGameFont* F, float fTargetWidth, LPCSTR pszText);

void dxApplicationRender::Copy(IApplicationRender& _in)
{
	*this = *(dxApplicationRender*)&_in;
}

void dxApplicationRender::LoadBegin()
{
	ll_hGeom.create(FVF::F_TL, RCache.Vertex.Buffer(), RCache.QuadIB);
	sh_progress.create("hud\\default", "ui\\lz_load_dial");
	hLevelLogo_Add.create("hud\\default", "ui\\lz_loading_strip");

	ll_hGeom2.create(FVF::F_TL, RCache.Vertex.Buffer(),NULL);

	//Discord
	discord_gameinfo.loadscreen = true;

	// demonized: handled in separate thread
	/*if (psDeviceFlags2.test(rsDiscord))
		updateDiscordPresence();*/
}

void dxApplicationRender::destroy_loading_shaders()
{
	hLevelLogo.destroy();
	sh_progress.destroy();
	hLevelLogo_Add.destroy();

	//Discord
	discord_gameinfo.loadscreen = false;
	discord_gameinfo.ex_update = true;

	// demonized: handled in separate thread
	/*if (psDeviceFlags2.test(rsDiscord))
	{
		discord_gameinfo.ex_update = true;
		updateDiscordPresence();
	}*/
}

void dxApplicationRender::setLevelLogo(LPCSTR pszLogoName)
{
	hLevelLogo.create("hud\\default", pszLogoName);
}

void dxApplicationRender::KillHW()
{
	ZeroMemory(&HW, sizeof(CHW));
}


extern bool use_reshade;
extern void render_reshade_effects();

void dxApplicationRender::load_draw_internal(CApplication& owner)
{
#if defined(USE_DX10) || defined(USE_DX11)
	//	TODO: DX10: remove this???
	RImplementation.rmNormal();
	RCache.set_RT(HW.pBaseRT);
	RCache.set_ZB(HW.pBaseZB);
#endif	//	USE_DX10

#if defined(USE_DX10) || defined(USE_DX11)
	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	HW.pContext->ClearRenderTargetView(RCache.get_RT(), ColorRGBA);
#else	//	USE_DX10
	CHK_DX(HW.pDevice->Clear(0,0,D3DCLEAR_TARGET,D3DCOLOR_ARGB(0,0,0,0),1,0));
#endif	//	USE_DX10

	if (use_reshade)
		render_reshade_effects();

	if (!sh_progress)
	{
		return;
	}

#if defined(USE_DX10) || defined(USE_DX11)
	//	TODO: DX10: remove this
	//	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 1.0f, 0.0f};
	//	HW.pContext->ClearRenderTargetView( RCache.get_RT(), ColorRGBA);
	//	HW.pContext->ClearDepthStencilView( RCache.get_ZB(), D3D_CLEAR_DEPTH|D3D_CLEAR_STENCIL, 1.0f, 0);
#endif	//	USE_DX10

	const float w = float(Device.dwWidth);
	const float h = float(Device.dwHeight);
	const float unit = _min(w / 1920.f, h / 1080.f);
	const float inset = 96.f * unit;

	// Use a fresh UV rectangle for each draw: draw_face normalizes it in place.
	auto quad = [&](ref_shader& shader, float x, float y, float width, float height,
	                float l, float t, float r, float b)
	{
		Frect dst, uv;
		dst.lt.set(x - .5f, y - .5f);
		dst.rb.set(x + width - .5f, y + height - .5f);
		uv.lt.set(l, t);
		uv.rb.set(r, b);
		draw_face(shader, dst, uv, Fvector2().set(1, 1));
	};

	// Random level art has a transparent rounded frame inside a 2048x1024 sheet.
	// Keep its centre and aspect ratio, cropping only the perimeter and overscan.
	if (hLevelLogo)
	{
		const float cropH = 640.f;
		const float cropW = 1840.f;
		const float scale = _max(w / cropW, h * .80f / cropH);
		const float u = w / (4096.f * scale);
		quad(hLevelLogo, 0, h * .45f - scale * cropH * .5f, w, scale * cropH,
		     .5f - u, 79.f / 1024.f, .5f + u, 719.f / 1024.f);
	}

	// Feather the skyline and foreground into black. The logo and progress
	// samples live below the fade in the same texture.
	quad(hLevelLogo_Add, 0, 0, w, h, 0, 0, 1, 767.f / 1024.f);
	quad(hLevelLogo_Add, (w - 320.f * unit) * .5f, 53.f * unit, 320.f * unit, 108.f * unit,
	     0, 780.f / 1024.f, 672.f / 1024.f, 1006.f / 1024.f);

	const float fraction = owner.max_load_stage > 0
		? _min(1.f, _max(0.f, (float(owner.load_stage) + 1.f) / float(owner.max_load_stage))) : 0.f;
	const int percent = int(fraction * 100.f + .5f);
	const float dial = 92.f * unit;
	const float dialX = w - inset - dial;
	const float dialY = h - 176.f * unit;
	const int u = (percent % 11) * 92;
	const int v = (percent / 11) * 92;
	quad(sh_progress, dialX, dialY, dial, dial, u/1024.f, v/1024.f, (u+92)/1024.f, (v+92)/1024.f);

	VERIFY(owner.pFontSystem);
	auto* font = owner.pFontSystem;
	font->Clear();
	font->SetAligment(CGameFont::alCenter);
	font->SetColor(color_rgba(240, 233, 212, 255));
	font->OutSet(dialX + dial * .5f, dialY + (dial - font->GetHeight()) * .5f);
	font->OutNext("%d%%", percent);
	font->SetAligment(CGameFont::alLeft);
	font->SetColor(color_rgba(231, 183, 107, 255));
	font->OutSet(inset, h - 187.f * unit);
	if (owner.ls_header[0] || owner.ls_tip_number[0])
		font->OutNext("%s  %s", owner.ls_header, owner.ls_tip_number);
	font->SetColor(color_rgba(225, 222, 209, 255));
	font->OutSet(inset, h - 146.f * unit);
	draw_multiline_text(font, _min(935.f * unit, dialX - inset * 2), owner.ls_tip);
	font->OnRender();
	font->SetAligment(CGameFont::alCenter);
}

void dxApplicationRender::draw_face(ref_shader& sh, Frect& coords, Frect& tex_coords, const Fvector2& tsz)
{
	u32 Offset;
	u32 C = 0xffffffff;
	FVF::TL* pv = NULL;

	tex_coords.lt.x /= tsz.x;
	tex_coords.lt.y /= tsz.y;
	tex_coords.rb.x /= tsz.x;
	tex_coords.rb.y /= tsz.y;

	pv = (FVF::TL*)RCache.Vertex.Lock(4, ll_hGeom.stride(), Offset);
	pv->set(coords.lt.x, coords.rb.y, C, tex_coords.lt.x, tex_coords.rb.y);
	pv++;
	pv->set(coords.lt.x, coords.lt.y, C, tex_coords.lt.x, tex_coords.lt.y);
	pv++;
	pv->set(coords.rb.x, coords.rb.y, C, tex_coords.rb.x, tex_coords.rb.y);
	pv++;
	pv->set(coords.rb.x, coords.lt.y, C, tex_coords.rb.x, tex_coords.lt.y);
	pv++;
	RCache.Vertex.Unlock(4, ll_hGeom.stride());

	RCache.set_Shader(sh);
	RCache.set_Geometry(ll_hGeom);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

#define IsSpace(ch)       ((ch) == ' ' || (ch) == '\t' || (ch) == '\r' || (ch) == '\n' || (ch) == ',' || (ch) == '.' || (ch) == ':' || (ch) == '!')

void parse_word(LPCSTR str, CGameFont* font, float& length, LPCSTR& next_word)
{
	length = 0.0f;
	while (*str && !IsSpace(*str))
	{
		//		length  += font->GetCharTC(*str).z;
		length += font->SizeOf_(*str);
		++str;
	}
	next_word = (*str) ? str + 1 : str;
}

void draw_multiline_text(CGameFont* F, float fTargetWidth, LPCSTR pszText)
{
	if (!pszText || xr_strlen(pszText) == 0)
		return;

	LPCSTR ch = pszText;
	float curr_word_len = 0.0f;
	LPCSTR next_word = NULL;

	float curr_len = 0.0f;
	string512 buff;
	buff[0] = 0;
	while (*ch)
	{
		parse_word(ch, F, curr_word_len, next_word);
		if (curr_len + curr_word_len > fTargetWidth)
		{
			F->OutNext("%s", buff);
			curr_len = 0.0f;
			buff[0] = 0;
		}
		else
		{
			curr_len += curr_word_len;
			strncpy_s(buff + xr_strlen(buff), sizeof(buff) - xr_strlen(buff), ch, next_word - ch);
			ch = next_word;
		}
		if (0 == *next_word) //end of text
		{
			strncpy_s(buff + xr_strlen(buff), sizeof(buff) - xr_strlen(buff), ch, next_word - ch);
			F->OutNext("%s", buff);
			break;
		}
	}
}

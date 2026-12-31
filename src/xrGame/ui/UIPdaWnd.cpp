#include "stdafx.h"
#include "../ai_space.h"
#include "../../xrServerEntities/script_engine.h"
#include "UIPdaWnd.h"
#include "../Pda.h"
#include "../netcoop.h"
#include "../xr_level_controller.h"
#include <dinput.h>

#include "xrUIXmlParser.h"
#include "UIXmlInit.h"
#include "UIInventoryUtilities.h"

#include "../level.h"
#include "UIGameCustom.h"

#include "UIStatic.h"
#include "UIFrameWindow.h"
#include "UITabControl.h"
#include "UIMapWnd.h"
#include "UIFrameLineWnd.h"
#include "object_broker.h"
#include "UIMessagesWindow.h"
#include "UIMainIngameWnd.h"
#include "UITabButton.h"
#include "UIAnimatedStatic.h"

#include "UIHelper.h"
#include "UIHint.h"
#include "UIBtnHint.h"
#include "UITaskWnd.h"
#include "UIRankingWnd.h"
#include "UILogsWnd.h"

#include "UIScriptWnd.h"

#include "Actor.h"
#include "Inventory.h"
#include "../xrEngine/XR_IOConsole.h"
#include "ui\UIProgressBar.h"
#include "player_hud.h"

u32 g_pda_info_state = 0;

void RearrangeTabButtons(CUITabControl* pTab);

CUIPdaWnd::CUIPdaWnd()
{
	pUITaskWnd = NULL;
	pUIRankingWnd = NULL;
	pUILogsWnd = NULL;
	m_hint_wnd = NULL;
	m_battery_bar = NULL;
	m_power = 0.f;
	last_cursor_pos.set(UI_BASE_WIDTH / 2.f, UI_BASE_HEIGHT / 2.f);
	m_cursor_box.set(117.f, 39.f, UI_BASE_WIDTH - 121.f, UI_BASE_HEIGHT - 37.f);
	g_pda_xml_path = "pda.xml";
	Init();
}

CUIPdaWnd::~CUIPdaWnd()
{
	delete_data(pUITaskWnd);
	delete_data(pUIRankingWnd);
	delete_data(pUILogsWnd);
	delete_data(m_hint_wnd);
	delete_data(UINoice);
}

void CUIPdaWnd::Init()
{
	CUIXml uiXml;
	uiXml.Load(CONFIG_PATH, UI_PATH, GetPdaXml());

	m_pActiveDialog = NULL;
	m_sActiveSection = "";

	CUIXmlInit::InitWindow(uiXml, "main", 0, this);

	UIMainPdaFrame = UIHelper::CreateStatic(uiXml, "background_static", this);
	m_caption = UIHelper::CreateTextWnd(uiXml, "caption_static", this);
	m_caption_const = (m_caption->GetText());
	m_clock = UIHelper::CreateTextWnd(uiXml, "clock_wnd", this);

	/*
		m_anim_static			= xr_new<CUIAnimatedStatic>();
		AttachChild				(m_anim_static);
		m_anim_static->SetAutoDelete(true);
		CUIXmlInit::InitAnimatedStatic(uiXml, "anim_static", 0, m_anim_static);
	*/
	//m_btn_close = UIHelper::Create3tButton(uiXml, "close_button", this);
	m_hint_wnd = UIHelper::CreateHint(uiXml, "hint_wnd");

	m_battery_bar = xr_new<CUIProgressBar>();
	m_battery_bar->SetAutoDelete(true);
	AttachChild(m_battery_bar);
	CUIXmlInit::InitProgressBar(uiXml, "battery_bar", 0, m_battery_bar);
	m_battery_bar->Show(true);

	pUITaskWnd = xr_new<CUITaskWnd>();
	pUITaskWnd->hint_wnd = m_hint_wnd;
	pUITaskWnd->Init();

	//-		pUIFactionWarWnd				= xr_new<CUIFactionWarWnd>();
	//-		pUIFactionWarWnd->hint_wnd		= m_hint_wnd;
	//-		pUIFactionWarWnd->Init			();

	pUIRankingWnd = xr_new<CUIRankingWnd>();
	pUIRankingWnd->Init();

	pUILogsWnd = xr_new<CUILogsWnd>();
	pUILogsWnd->Init();

	UITabControl = xr_new<CUITabControl>();
	UITabControl->SetAutoDelete(true);
	AttachChild(UITabControl);
	CUIXmlInit::InitTabControl(uiXml, "tab", 0, UITabControl);
	UITabControl->SetMessageTarget(this);
	// The four-tab PDA strip runs in the opposite direction to the legacy atlas.
	if (0 == xr_strcmp(uiXml.Read("background_static:texture", 0, ""), "ui\\lz_ix_glass"))
	{
		for (auto* tab : *UITabControl->GetButtonsVector())
			tab->m_slantRight = true;
	}

	RebuildExtraTabs();

	UINoice = xr_new<CUIStatic>();
	UINoice->SetAutoDelete(true);
	CUIXmlInit::InitStatic(uiXml, "noice_static", 0, UINoice);

	//	RearrangeTabButtons		(UITabControl);
}

void CUIPdaWnd::RebuildExtraTabs()
{
	if (!UITabControl)
		return;

	shared_str active = UITabControl->GetActiveId();

	UITabControl->RemoveDynamicTabs();
	::luabind::functor<void> build_tabs;
	if (ai().script_engine().functor("pda_dynamic_tabs.build_extra_tabs", build_tabs))
		build_tabs(UITabControl);
	UITabControl->RecalcScroll();

	if (active.size())
	{
		CUITabButton* btn = UITabControl->GetButtonById(active);
		if (btn && !btn->m_dynamic)
		{
			UITabControl->EnsureVisible(active);
			return;
		}
		if (!btn)
		{
			TABS_VECTOR* tabs = UITabControl->GetButtonsVector();
			active = tabs->empty() ? "" : (*tabs)[0]->m_btn_id;
		}
		if (active.size())
		{
			UITabControl->ResetTab();
			UITabControl->SetActiveTab(active);
		}
	}
}

void CUIPdaWnd::SetPdaXml(LPCSTR xml)
{
	if (m_pActiveDialog) {
		if (UIMainPdaFrame->IsChild(m_pActiveDialog)) {
			UIMainPdaFrame->DetachChild(m_pActiveDialog);
		}
		m_pActiveDialog->Show(false);
	}

	g_pda_xml_path = xml;
	Init();
}

void CUIPdaWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	switch (msg)
	{
	case TAB_CHANGED:
		{
			if (pWnd == UITabControl)
			{
				SetActiveSubdialog(UITabControl->GetActiveId());
			}
			break;
		}
	case BUTTON_CLICKED:
		{
			if (pWnd == m_btn_close)
			{
				if (smart_cast<CPda*>(Actor()->inventory().ActiveItem()))
					Actor()->inventory().Activate(NO_ACTIVE_SLOT);
			}
			break;
		}
	default:
		{
			if (m_pActiveDialog)
				m_pActiveDialog->SendMessage(pWnd, msg, pData);
		}
	};
}

bool CUIPdaWnd::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
	switch (mouse_action)
	{
	case WINDOW_LBUTTON_DOWN:
	case WINDOW_RBUTTON_DOWN:
	case WINDOW_LBUTTON_UP:
	case WINDOW_RBUTTON_UP:
	{
		CPda* pda = smart_cast<CPda*>(Actor()->inventory().ActiveItem());
		if (pda)
		{
			if (pda->IsPending())
				return true;

			if (mouse_action == WINDOW_LBUTTON_DOWN)
				bButtonL = true;
			else if (mouse_action == WINDOW_RBUTTON_DOWN)
				bButtonR = true;
			else if (mouse_action == WINDOW_LBUTTON_UP)
				bButtonL = false;
			else if (mouse_action == WINDOW_RBUTTON_UP)
				bButtonR = false;
		}
		break;
	}
	}
	CUIDialogWnd::OnMouseAction(x, y, mouse_action);
	return true; //always true because StopAnyMove() == false
}

void CUIPdaWnd::MouseMovement(float x, float y)
{
	CPda* pda = smart_cast<CPda*>(Actor()->inventory().ActiveItem());
	if (!pda) return;

	x *= .1f;
	y *= .1f;
	clamp(x, -.15f, .15f);
	clamp(y, -.15f, .15f);

	if (_abs(x) < .05f)
		x = 0.f;

	if (_abs(y) < .05f)
		y = 0.f;

	bool buttonpressed = (bButtonL || bButtonR);

	target_buttonpress = (buttonpressed ? -.0015f : 0.f);
	target_joystickrot.set(x*-.75f, 0.f, y*.75f);

	x += y * pda->m_thumb_rot[0];
	y += x * pda->m_thumb_rot[1];

	g_player_hud->m_bone_callback_params[r_finger0]->m_target.set(y*.15f, y*-.05f, (x*-.15f) + (buttonpressed ? .002f : 0.f));
	g_player_hud->m_bone_callback_params[r_finger01]->m_target.set(0.f, 0.f, (x*-.25f) + (buttonpressed ? .01f : 0.f));
	g_player_hud->m_bone_callback_params[r_finger02]->m_target.set(0.f, 0.f, (x*.75f) + (buttonpressed ? .025f : 0.f));
}

void CUIPdaWnd::Show(bool status)
{
	if (m_pKeyboardCapturer)
		SetKeyboardCapture(m_pKeyboardCapturer, false);
	inherited::Show(status);
	if (status)
	{
		InventoryUtilities::SendInfoToActor("ui_pda");

		::luabind::functor<bool> first;
        if(netcoop::pure_client() && ai().script_engine().functor("netcoop_pdanet_ui.first_lock",first) && first()){
            SetActiveSubdialog("eptNetwork");
            UITabControl->SetActiveTab("eptNetwork");
        }
        else if (m_sActiveSection == NULL || strcmp(m_sActiveSection.c_str(), "") == 0)
		{
			SetActiveSubdialog("eptTasks");
			UITabControl->SetActiveTab("eptTasks");
		}
		else
			SetActiveSubdialog(m_sActiveSection);

		CurrentGameUI()->HideActorMenu();
	}
	else
	{
		InventoryUtilities::SendInfoToActor("ui_pda_hide");
		CurrentGameUI()->UIMainIngameWnd->SetFlashIconState_(CUIMainIngameWnd::efiPdaTask, false);
		if (m_pActiveDialog)
		{
			m_pActiveDialog->Show(false);
			m_pActiveDialog = pUITaskWnd; //hack for script window
		}
		g_btnHint->Discard();
		g_statHint->Discard();
	}
}

void CUIPdaWnd::Update()
{
	inherited::Update();
	if (m_pActiveDialog)
		m_pActiveDialog->Update();

	m_clock->TextItemControl().SetText(
		InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes).c_str());

	m_battery_bar->SetProgressPos(m_power);

	pUILogsWnd->PerformWork();
}

void CUIPdaWnd::SetActiveSubdialog(const shared_str& requested_section)
{
	shared_str section = requested_section;
	// A script tool can live inside a primary tab. Resolve its owning tab
	// before selecting the caption, so legacy shortcuts retain navigation.
	::luabind::functor<LPCSTR> resolve;
	if (ai().script_engine().functor("pda.resolve_subdialog", resolve))
	{
		LPCSTR target = resolve(section.c_str());
		if (target && target[0]) section = target;
	}
	if (m_pActiveDialog)
	{
		if (m_pKeyboardCapturer)
			SetKeyboardCapture(m_pKeyboardCapturer, false);
		//if (m_sActiveSection == section) return;
		if (UIMainPdaFrame->IsChild(m_pActiveDialog))
			UIMainPdaFrame->DetachChild(m_pActiveDialog);
		m_pActiveDialog->Show(false);
	}

	//if (UITabControl->GetActiveId() != section)
	//{
	//	UITabControl->SetActiveTab(section);
	//}

	if (section == "eptTasks")
	{
		m_pActiveDialog = pUITaskWnd;
	}
	else if (section == "eptRanking")
	{
		m_pActiveDialog = pUIRankingWnd;
	}
	else if (section == "eptLogs")
	{
		m_pActiveDialog = pUILogsWnd;
	}

	::luabind::functor<CUIDialogWndEx*> funct;
	if (ai().script_engine().functor("pda.set_active_subdialog", funct))
	{
		CUIDialogWndEx* ret = funct((LPCSTR)section.c_str());
		CUIWindow* pScriptWnd = ret ? smart_cast<CUIWindow*>(ret) : (0);
		if (pScriptWnd)
			m_pActiveDialog = pScriptWnd;
	}

	if (m_pActiveDialog)
	{
		if (!UIMainPdaFrame->IsChild(m_pActiveDialog))
			UIMainPdaFrame->AttachChild(m_pActiveDialog);
		m_pActiveDialog->Show(true);
		m_sActiveSection = section;
	}
	else
	{
		m_sActiveSection = "";
	}

	SetActiveCaption();
}

void CUIPdaWnd::SetActiveCaption()
{
	TABS_VECTOR* btn_vec = UITabControl->GetButtonsVector();
	TABS_VECTOR::iterator it_b = btn_vec->begin();
	TABS_VECTOR::iterator it_e = btn_vec->end();
	for (; it_b != it_e; ++it_b)
	{
		if ((*it_b)->m_btn_id == m_sActiveSection)
		{
			LPCSTR cur = (*it_b)->TextItemControl()->GetText();
			string256 buf;
			strconcat(sizeof(buf), buf, m_caption_const.c_str(), cur);
			SetCaption(buf);
			UITabControl->Show(true);
			m_clock->Show(true);
			m_caption->Show(!netcoop::pure_client());
			m_battery_bar->Show(true);
			return;
		}
	}

	UITabControl->Show(false);
	//m_clock->Show(false);
	m_caption->Show(false);
	//m_battery_bar->Show(false);
}

#include "UICursor.h"

void CUIPdaWnd::ResetCursor()
{
	if (!last_cursor_pos.similar({ 0.f, 0.f }))
		GetUICursor().SetUICursorPosition(last_cursor_pos);
}

void CUIPdaWnd::Show_SecondTaskWnd(bool status)
{
	if (status)
	{
		SetActiveSubdialog("eptTasks");
	}
	pUITaskWnd->Show_TaskListWnd(status);
}

void CUIPdaWnd::Show_MapLegendWnd(bool status)
{
	if (status)
	{
		SetActiveSubdialog("eptTasks");
	}
	pUITaskWnd->ShowMapLegend(status);
}

void CUIPdaWnd::Draw()
{
	if (Device.dwFrame == dwPDAFrame)
		return;

	dwPDAFrame = Device.dwFrame;

	inherited::Draw();
	//.	DrawUpdatedSections();
	DrawHint();
	UINoice->Draw(); // over all
}

void CUIPdaWnd::DrawHint()
{
	if (m_sActiveSection == "eptTasks")
	{
		pUITaskWnd->DrawHint();
	}
	else if (m_sActiveSection == "eptRanking")
	{
		pUIRankingWnd->DrawHint();
	}
	else if (m_sActiveSection == "eptLogs")
	{
	}
	m_hint_wnd->Draw();
}

void CUIPdaWnd::UpdatePda()
{
	pUILogsWnd->UpdateNews();

	if (m_sActiveSection == "eptTasks")
	{
		pUITaskWnd->ReloadTaskInfo();
	}
}

void CUIPdaWnd::UpdateRankingWnd()
{
	pUIRankingWnd->Update();
}

void CUIPdaWnd::Reset()
{
	inherited::ResetAll();

	if (pUITaskWnd) pUITaskWnd->ResetAll();
	if (pUIRankingWnd) pUIRankingWnd->ResetAll();
	if (pUILogsWnd) pUILogsWnd->ResetAll();
}

void CUIPdaWnd::SetCaption(LPCSTR text)
{
	m_caption->SetText(text);
}

void RearrangeTabButtons(CUITabControl* pTab)
{
	TABS_VECTOR* btn_vec = pTab->GetButtonsVector();
	TABS_VECTOR::iterator it = btn_vec->begin();
	TABS_VECTOR::iterator it_e = btn_vec->end();

	Fvector2 pos;
	pos.set((*it)->GetWndPos());
	float size_x;

	for (; it != it_e; ++it)
	{
		(*it)->SetWndPos(pos);
		(*it)->AdjustWidthToText();
		size_x = (*it)->GetWndSize().x + 30.0f;
		(*it)->SetWidth(size_x);
		pos.x += size_x - 6.0f;
	}

	pTab->SetWidth(pos.x + 5.0f);
	pos.x = pTab->GetWndPos().x - pos.x;
	pos.y = pTab->GetWndPos().y;
	pTab->SetWndPos(pos);
}

void CUIPdaWnd::Enable(bool status)
{
	if (status)
		ResetCursor();
	else
	{
		g_player_hud->reset_thumb(false);
		ResetJoystick(false);
		bButtonL = false;
		bButtonR = false;
	}

	inherited::Enable(status);
}

bool CUIPdaWnd::HasTextFocus() const
{
	return m_pKeyboardCapturer != nullptr ||
		(m_sActiveSection == "eptTasks" && pUITaskWnd && pUITaskWnd->GetMapWnd() && pUITaskWnd->GetMapWnd()->InkTyping());
}

bool CUIPdaWnd::StopAnyMove()
{
	// Block walking/actions only while a text input field or map note is focused.
	return HasTextFocus();
}

bool CUIPdaWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
	// A focused edit (including an edit inside a script tab) owns raw keys.
	// The 3D PDA used to translate them into item actions before the captured
	// child received anything, so letters, paste and backspace never arrived.
	if (!IsShown()) return false;
    if (m_sActiveSection=="eptTasks" && pUITaskWnd && pUITaskWnd->GetMapWnd()->InkKey(dik,keyboard_action)) return true;

	if (netcoop::pure_client())
	{
		// Only Escape closes a network PDA. Raw letters, Tab, Enter and
		// Ctrl shortcuts go to its controls without invoking inventory actions.
		if (dik == DIK_ESCAPE)
		{
			if (keyboard_action == WINDOW_KEY_PRESSED)
			{
				CPda* held = Actor() ? smart_cast<CPda*>(Actor()->inventory().ActiveItem()) : nullptr;
				if (!held || !held->Action(kQUIT, CMD_START)) HideDialog();
			}
			return true;
		}
		// Respect captured text input and the network device's navigation lock.
		if (!m_pKeyboardCapturer && keyboard_action == WINDOW_KEY_PRESSED &&
			UITabControl && UITabControl->IsShown() && UITabControl->IsEnabled())
		{
			if (dik == DIK_Q || dik == DIK_E)
			{
				static const char* const order[] = {"eptNetwork", "eptTasks", "eptRanking", "eptLogs"};
				const shared_str active = UITabControl->GetActiveId();
				for (int i = 0; i < 4; ++i)
				{
					if (active != order[i]) continue;
					const shared_str next(order[(i + (dik == DIK_E ? 1 : 3)) % 4]);
					CUITabButton* tab = UITabControl->GetButtonById(next);
					if (tab && tab->IsEnabled())
					{
						UITabControl->SetActiveTab(next);
						return true;
					}
					break;
				}
			}
			// The focused edit and the PDA lock have priority over every action below.
			const shared_str source = UITabControl->GetActiveId();
			const bool fromChat = source == "eptNetwork";
			const bool shortcut = dik == DIK_TAB || dik == DIK_V || dik == DIK_C || dik == DIK_G || dik == DIK_L;
			if (fromChat && (shortcut || dik == DIK_F || dik == DIK_K || dik == DIK_R))
			{
				::luabind::functor<bool> dispatch;
				if (!ai().script_engine().functor("netcoop_pdanet_ui.footer_action", dispatch) || !dispatch(dik))
					return inherited::OnKeyboardAction(dik, keyboard_action);
				if (!shortcut) return true;
			}
			if (shortcut && (fromChat || source == "eptRanking" || source == "eptLogs"))
			{
				CUITabButton* map = UITabControl->GetButtonById("eptTasks");
				if (!map || !map->IsEnabled()) return true;
				UITabControl->SetActiveTab("eptTasks");
				if (!pUITaskWnd || m_pActiveDialog != pUITaskWnd || !pUITaskWnd->IsShown()) return true;
				if (dik == DIK_L) { pUITaskWnd->ShowMapLegend(true); return true; }
				if (dik == DIK_G) { pUITaskWnd->ShowMapTools(); return true; }
			}
			if (pUITaskWnd && m_pActiveDialog == pUITaskWnd && pUITaskWnd->IsShown())
			{
				switch (dik)
				{
				case DIK_K: if (pUITaskWnd->ToggleMapTools()) return true; break;
				case DIK_L: pUITaskWnd->Switch_ShowMapLegend(); return true;
				case DIK_V: pUITaskWnd->GetMapWnd()->ViewActor(); return true;
				case DIK_C: pUITaskWnd->FocusPdaTask(); return true;
				case DIK_TAB: pUITaskWnd->TogglePdaTasks(); return true;
				}
			}
		}
		if (m_pKeyboardCapturer || dik < MOUSE_1 || dik > MOUSE_8)
			return inherited::OnKeyboardAction(dik, keyboard_action);
		// Mouse buttons still focus and operate the 3D PDA itself.
	}
	if (m_pKeyboardCapturer)
		return inherited::OnKeyboardAction(dik, keyboard_action);
	if (IsShown() && (keyboard_action == WINDOW_KEY_PRESSED || keyboard_action == WINDOW_KEY_RELEASED))
	{
		if (!psActorFlags.test(AF_3D_PDA) && keyboard_action == WINDOW_KEY_PRESSED)
		{
			EGameActions action = get_binded_action(dik);

			if (action == kQUIT || action == kINVENTORY || action == kACTIVE_JOBS)
			{
				HideDialog();
				return  action == kQUIT;
			}

			return inherited::OnKeyboardAction(dik, keyboard_action);
		}

		CPda* pda = smart_cast<CPda*>(Actor()->inventory().ActiveItem());

		if (!pda)
			return inherited::OnKeyboardAction(dik, keyboard_action);

		return pda->Action(get_binded_action(dik), keyboard_action == WINDOW_KEY_PRESSED ? CMD_START : CMD_STOP);
	}
	return inherited::OnKeyboardAction(dik, keyboard_action);
}

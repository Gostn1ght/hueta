"""CI-only execution of the actual remote question and reply methods."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os, subprocess

if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks must run in GitHub Actions')
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/ui/UITalkWnd.cpp').read_text(encoding='utf-8-sig')
start=text.index('void CUITalkWnd::AskQuestion()')
ask=text[start:text.index('\n\tif (m_bNeedToUpdateQuestions) return;',start)]+'\n}\n'
start=text.index('void CUITalkWnd::UpdateNetcoopRemote()')
reply=text[start:text.index('\nvoid CUITalkWnd::Update()',start)]
remote=text[text.index('void CUITalkWnd::Update()'):text.index('\n\t//',text.index('void CUITalkWnd::Update()'))]
assert 'ClearQuestions' not in remote
remote+='\n}\n'
source=r'''
#include <cassert>
#include <deque>
#include <string>
#include <vector>
using u16=unsigned short; using u32=unsigned;
struct DeviceState{unsigned dwTimeGlobal=0;}Device;
template<class... T>void Msg(const char*,T...){}
namespace netcoop{
struct Line{std::string text;bool npc=false;};
struct Choice{std::string text,id;bool finalizer=false;};
struct TalkState{u16 npc=7;bool open=true,trade=false,mechanic=false;std::vector<Line>lines;std::vector<Choice>choices;};
std::deque<TalkState>states;unsigned sends=0;
void client_talk_choose(const char*){++sends;}
bool client_take_talk_state(TalkState& out){if(states.empty())return false;out=states.front();states.pop_front();return true;}
}
struct CGameObject{};
template<class T,class U>T smart_cast(U* value){return static_cast<T>(value);}
int g_actor=0;
struct Owner:CGameObject{u16 object_id(){return 7;}const char*Name(){return "npc";}bool NeedOsoznanieMode(){return false;}bool IsTalking(){return true;}};
struct Dialog{std::string m_ClickedQuestionID="one";bool mechanic_mode=false;unsigned questions=2,clears=0;
void ClearQuestions(){questions=0;++clears;}void SetOsoznanieMode(bool){}void UpdateButtonsLayout(bool,bool){} };
struct Base{void Update(){}};
struct CUITalkWnd:Base{
using inherited=Base;
Owner*m_pActor=nullptr;bool b_disable_break=false;
bool m_netcoop_remote=true,m_netcoop_waiting=false,m_netcoop_clear_questions=false,m_netcoop_trade=false;
unsigned m_netcoop_wait_until=0;Owner *m_pOthersInvOwner=nullptr,*m_pOurInvOwner=nullptr;Dialog*UITalkDialogWnd=nullptr;
void AskQuestion();void UpdateNetcoopRemote();void Update();void UpdateCameraDirection(CGameObject*){}void AddAnswer(const std::string&,const char*){}
void AddQuestion(const std::string&,const std::string&,u32,bool){++UITalkDialogWnd->questions;}
void StopTalk(){m_netcoop_remote=false;}
};
'''+ask+reply+remote+r'''
int main(){
 Owner owner;Dialog dialog;CUITalkWnd window;window.m_pOthersInvOwner=&owner;window.m_pOurInvOwner=&owner;window.UITalkDialogWnd=&dialog;
 window.AskQuestion();assert(netcoop::sends==1&&window.m_netcoop_waiting&&dialog.questions==2&&!window.m_netcoop_clear_questions);
 window.AskQuestion();assert(netcoop::sends==1&&dialog.questions==2);
 window.Update();assert(dialog.questions==2&&dialog.clears==0);
 netcoop::TalkState stale;stale.npc=8;netcoop::states.push_back(stale);window.UpdateNetcoopRemote();assert(dialog.clears==0);
 netcoop::TalkState state;state.choices.push_back({"next","two",false});netcoop::states.push_back(state);
 window.UpdateNetcoopRemote();assert(!window.m_netcoop_waiting&&dialog.questions==1&&dialog.clears==1);
 window.AskQuestion();assert(netcoop::sends==2);
 Device.dwTimeGlobal=3001;window.AskQuestion();assert(netcoop::sends==2);
 Device.dwTimeGlobal=10001;window.Update();assert(!window.m_netcoop_remote&&netcoop::sends==2);
}
'''
with TemporaryDirectory() as tmp:
    folder=Path(tmp);cpp=folder/'talk.cpp';exe=folder/('talk.exe' if os.name=='nt' else 'talk')
    cpp.write_text(source)
    args=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)])
    subprocess.run(args,cwd=folder,check=True);subprocess.run([str(exe)],cwd=folder,check=True)
print('PASS actual remote talk: choices stay visible while pending, repeated click blocked, matching reply replaces once')

#include "../netcoop.h"
#include "UIStatic.h"
#include "../Include/xrRender/UIShader.h"
#include "../Include/xrRender/UIRender.h"
#include <fstream>
#include <vector>
#include <string>

// Stored against the global map's normalized coordinates, never the moving 3D screen.
class LzMapInk {
    struct Point {float x,y;};
    struct Mark {u32 color; float size; std::vector<Point> pts; std::string text;};
    using Page=std::vector<Mark>;
    Page page;
    std::vector<Page> undo,redo;
    CUIStatic atlas,icons[12];
    bool choosing=false;
    Point pin{},popup{};
    int pinEdit=-1;
    int symbol(const Mark& m) const{
        return m.text.size()==2 && m.text[0]==1 && m.text[1]>='A' && m.text[1]<'M'?m.text[1]-'A':-1;
    }
    void icon(int i,Point q){
        icons[i].SetWndPos(Fvector2().set(q.x-12,q.y-12));
        icons[i].Draw();
    }
    int mode=0,pen=0,width=1;
    bool dragging=false,typing=false,dirty=false,english=false;
    Point anchor={};
    std::string line,path;
    Frect area,canvas;
    const u32 colors[5]={0xfff8eaca,0xffefac49,0xffec6c59,0xffb5dc91,0xff93dbed};
    static constexpr int limit=4000;
    int count()const{int n=0;for(auto& m:page)n+=int(m.pts.size()+m.text.size());return n;}
    void checkpoint(){
        if(undo.size()>=24)undo.erase(undo.begin());
        undo.push_back(page); redo.clear();dirty=true;
    }
    void save(){
        if(!dirty||path.empty())return;
        const auto tmp=path+".tmp";
        std::ofstream out(tmp,std::ios::trunc);
        if(!out)return;
        out.precision(9);
        for(auto& m:page){
            out<<m.color<<' '<<m.size<<' '<<m.pts.size();
            for(auto p:m.pts)out<<' '<<p.x<<' '<<p.y;
            out<<' '<<m.text<<'\n';
        }
        out.close();
        if(out && MoveFileExA(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))dirty=false;
        else Msg("! [PDA] cannot save ink");
    }
    void finish(){
        if(typing&&!line.empty()&&page.size()<512&&count()+int(line.size())<limit){
            checkpoint();page.push_back({colors[pen],float(width+1),{anchor},line});
        }
        typing=dragging=false;line.clear();save();
    }
    Point local(Point p)const{return {(p.x-canvas.x1)/canvas.width(),(p.y-canvas.y1)/canvas.height()};}
    Point screen(Point p)const{return {canvas.x1+p.x*canvas.width(),canvas.y1+p.y*canvas.height()};}
    void bounds(CUIGlobalMap* gm,Frect rect){area=rect;gm->GetAbsoluteRect(canvas);}
    void point(float x,float y,u32 color,float u,float v){
        UIRender->PushPoint(UI().ClientToScreenScaledX(x),UI().ClientToScreenScaledY(y),0,color,u/1024.f,v/1024.f);
    }
    void quad(Point a,Point b,Point c,Point d,u32 color,float u=4,float v=1006,float w=1,float h=1){
        point(a.x,a.y,color,u,v);point(b.x,b.y,color,u+w,v);point(c.x,c.y,color,u+w,v+h);
        point(a.x,a.y,color,u,v);point(c.x,c.y,color,u+w,v+h);point(d.x,d.y,color,u,v+h);
    }
    void box(float x,float y,float w,float h,u32 col,float u=4,float v=1006,float tw=1,float th=1){
        quad({x,y},{x+w,y},{x+w,y+h},{x,y+h},col,u,v,tw,th);
    }
    void label(Point p,const std::string& str,u32 col,float weight){
        static const int advance[]={
#include "lz_ink_widths.inc"
        };
        float k=.48f+.04f*weight;
        for(unsigned char ch:str){
            float u=float(ch%32*32),v=float(ch/32*56);
            box(p.x+1,p.y-16,24*k,56*k,0xe0000000,u,v,32,56);
            box(p.x,p.y-17,24*k,56*k,col,u,v,32,56);
            p.x+=advance[ch]*k*.75f;
        }
    }
    void erase(Point q){
        for(auto it=page.begin();it!=page.end();){
            bool hit=false;
            Point a=screen(it->pts.front());
            if(!it->text.empty())hit=q.x>=a.x-5&&q.x<a.x+float(it->text.size())*8+5&&fabsf(q.y-a.y)<12;
            for(auto pt:it->pts){
                Point b=screen(pt);
                float dx=b.x-a.x,dy=b.y-a.y;
                float t=((q.x-a.x)*dx+(q.y-a.y)*dy)/(dx*dx+dy*dy+.0001f);
                clamp(t,0.f,1.f);
                if(hypotf(a.x+t*dx-q.x,a.y+t*dy-q.y)<8){hit=true;break;}
                a=b;
            }
            if(hit)it=page.erase(it);else ++it;
        }
    }
public:
    LzMapInk(){
        atlas.InitTexture("ui\\lz_ink");
        const char* ids[]={"loot","warn","ak","signal","death","ammo","rad","info","magn","bio","horizon","stash"};
        for(int i=0;i<12;i++){
            string128 id;xr_sprintf(id,"ui_icons_paw_pin_bwhr_%s64",ids[i]);
            icons[i].InitTexture(id);icons[i].SetStretchTexture(true);
            icons[i].SetWndSize(Fvector2().set(24,24));
        }
        string_path root;
        FS.update_path(root,"$app_data_root$","");
        std::string identity;
        std::ifstream last(std::string(root)+"netcoop_last_server.txt");
        std::getline(last,identity);
        LPCSTR account=netcoop::client_login();
        if(account)identity+=account;
        ::luabind::functor<LPCSTR> context;
        if(ai().script_engine().functor("netcoop_login_ui.ink_context",context)){
            LPCSTR value=context();if(value&&*value)identity=value;
        }
        u32 code=2166136261u;
        for(unsigned char ch:identity)code=(code^ch)*16777619u;
        path=std::string(root)+"lz_ink_"+std::to_string(code)+".txt";
        std::ifstream in(path);int total=0;
        while(in&&page.size()<512){
            Mark m;int n;
            if(!(in>>m.color>>m.size>>n)||n<1||n>limit-total||!(m.size>=1&&m.size<=4))break;
            m.pts.resize(n);
            for(auto& p:m.pts)if(!(in>>p.x>>p.y)||!(p.x>=0&&p.x<=1&&p.y>=0&&p.y<=1))return;
            in.get();std::getline(in,m.text);
            total+=n+int(m.text.size());if(m.text.size()>80||total>limit)break;
            page.push_back(m);
        }
    }
    void close(){finish();mode=0;}
    bool is_typing() const { return typing; }
    bool key(int k,EUIMessages action){
        if(choosing){
            if(k==DIK_ESCAPE && action==WINDOW_KEY_PRESSED)choosing=false;
            return true;
        }
        if(!typing&&!mode)return false;
        if(action!=WINDOW_KEY_PRESSED)return typing;
        if(k==DIK_ESCAPE){if(typing){line.clear();typing=false;}else close();return true;}
        if(!typing)return false;
        if(k==DIK_RETURN||k==DIK_NUMPADENTER){finish();return true;}
        if(k==DIK_BACK){if(!line.empty())line.pop_back();return true;}
        BYTE state[256]={};GetKeyboardState(state);
        state[VK_SHIFT]=(pInput->iGetAsyncKeyState(DIK_LSHIFT)||pInput->iGetAsyncKeyState(DIK_RSHIFT))?128:0;
        const HKL layout=GetKeyboardLayout(0);
        const UINT vk=MapVirtualKeyExW(k,MAPVK_VSC_TO_VK_EX,layout);
        wchar_t chars[4]={};
        if(vk&&ToUnicodeEx(vk,k,state,chars,4,0,layout)==1&&chars[0]>=32&&line.size()<80){
            char ch;BOOL used=FALSE;
            if(WideCharToMultiByte(1251,WC_NO_BEST_FIT_CHARS,chars,1,&ch,1,nullptr,&used)==1&&!used)line+=ch;
        }
        return true;
    }
    bool mouse(CUIGlobalMap* gm,Frect rect,Fvector2 cur,EUIMessages action){
        bounds(gm,rect);
        if(canvas.width()<=0||canvas.height()<=0)return false;
        if(dragging&&action==WINDOW_LBUTTON_UP){finish();return true;}
        if(choosing){
            if(action==WINDOW_LBUTTON_DOWN){
                float x=cur.x-popup.x,y=cur.y-popup.y;
                if(x>=0&&y>=0&&x<216&&y<72 && (pinEdit>=0 || (page.size()<512&&count()+3<=limit))){
                    int i=int(y/36)*6+int(x/36);
                    checkpoint();
                    Mark m{0xffffffffu,1,{pin},std::string(1,char(1))+char('A'+i)};
                    if(pinEdit>=0)page[pinEdit]=m;else page.push_back(m);
                    save();
                }
                choosing=false;
            }
            if(action==WINDOW_RBUTTON_DOWN)choosing=false;
            return true;
        }
        if(!area.in(cur)){if(dragging)finish();return false;}
        Point q{cur.x,cur.y};auto p=local(q);
        const float left=area.x1+8,top=area.y2-39;
        if(cur.y>=top&&cur.y<top+30&&cur.x>=left&&cur.x<left+464){
            if(dragging)finish();
            if(action==WINDOW_LBUTTON_DOWN){
                finish();int i=int((cur.x-left)/58);
                if(i<4)mode=i;
                else if(i==4)pen=(pen+1)%5;
                else if(i==5)width=(width+1)%4;
                else{
                    auto& from=i==6?undo:redo;auto& to=i==6?redo:undo;
                    if(!from.empty()){to.push_back(page);page=from.back();from.pop_back();dirty=true;save();}
                }
            }
            return true;
        }
        if(action==WINDOW_LBUTTON_DOWN && canvas.in(cur) &&
           (pInput->iGetAsyncKeyState(DIK_LSHIFT)||pInput->iGetAsyncKeyState(DIK_RSHIFT))){
            finish();pin=p;pinEdit=-1;
            for(int j=int(page.size())-1;j>=0;j--)if(symbol(page[j])>=0){
                auto a=screen(page[j].pts.front());
                if(hypotf(q.x-a.x,q.y-a.y)<13){pinEdit=j;pin=page[j].pts.front();break;}
            }
            popup={_max(area.x1+4,_min(q.x-108,area.x2-220)),_max(area.y1+4,_min(q.y-36,area.y2-76))};
            choosing=true;return true;
        }
        if(!mode||!canvas.in(cur))return false;
        if(action==WINDOW_RBUTTON_DOWN||action==WINDOW_RBUTTON_UP){if(action==WINDOW_RBUTTON_UP)close();return true;}
        if(action==WINDOW_LBUTTON_DOWN){
            finish();
            if(mode==2){typing=true;anchor=p;return true;}
            if(mode==1&&(page.size()>=512||count()>=limit))return true;
            checkpoint();dragging=true;
            if(mode==1)page.push_back({colors[pen],float(width+1),{p},""});else erase(q);
            return true;
        }
        if(action==WINDOW_MOUSE_MOVE&&dragging){
            if(!pInput->iGetAsyncBtnState(0)){finish();return true;}
            if(mode==3)erase(q);
            else if(mode==1&&count()<limit){
                auto last=screen(page.back().pts.back());
                if(hypotf(last.x-q.x,last.y-q.y)>1.5f)page.back().pts.push_back(p);
            }
            return true;
        }
        return action==WINDOW_LBUTTON_UP||action==WINDOW_LBUTTON_DB_CLICK||dragging;
    }
    void draw(CUIGlobalMap* gm,Frect rect){
        bounds(gm,rect);
        if(dragging){
            if(!pInput->iGetAsyncBtnState(0))finish();
            else{
                auto cur=GetUICursor().GetCursorPosition();
                if(canvas.in(cur)){
                    Point q{cur.x,cur.y};auto p=local(q);
                    if(mode==3)erase(q);
                    else if(mode==1&&!page.empty()&&count()<limit){
                        auto last=screen(page.back().pts.back());
                        if(hypotf(last.x-q.x,last.y-q.y)>1.5f)page.back().pts.push_back(p);
                    }
                }
            }
        }
        UI().PushScissor(area);
        UIRender->SetShader(*atlas.GetShader());
        UIRender->StartPrimitive(12*(count()+int(line.size())+40),IUIRender::ptTriList,UI().m_currentPointType);
        for(auto& m:page){
            auto a=screen(m.pts.front());
            if(symbol(m)>=0)continue;
            if(!m.text.empty()){label(a,m.text,m.color,m.size);continue;}
            if(m.pts.size()==1)box(a.x,a.y,m.size,m.size,m.color);
            for(size_t i=1;i<m.pts.size();i++){
                auto b=screen(m.pts[i]);
                float dx=b.x-a.x,dy=b.y-a.y,inv=.5f*m.size/(hypotf(dx,dy)+.0001f);
                float u=-dy*inv,v=dx*inv;
                quad({a.x+u,a.y+v},{b.x+u,b.y+v},{b.x-u,b.y-v},{a.x-u,a.y-v},m.color);a=b;
            }
        }
        if(typing)label(screen(anchor),line+"_",colors[pen],float(width+1));
        for(int i=0;i<8;i++){
            float x=area.x1+8+58.f*i,y=area.y2-39;
            box(x,y,57,30,i==mode?0xffc9b18b:0xef121211);
            box(x,y+2,57,25,i==mode?0xff100f0e:0xffe6d9c1,float(128*i),english?504.f:456.f,128,48);
            if(i==4||i==5)box(x+8,y+28,40,i==4?2.f:float(width+1),colors[pen]);
        }
        UIRender->FlushPrimitive();
        for(auto& m:page)if(symbol(m)>=0){
            auto a=screen(m.pts.front());if(a.y<area.y2-42)icon(symbol(m),a);
        }
        if(choosing){
            UIRender->SetShader(*atlas.GetShader());
            UIRender->StartPrimitive(100,IUIRender::ptTriList,UI().m_currentPointType);
            box(popup.x-3,popup.y-3,222,78,0xff121211);
            box(popup.x-3,popup.y-3,222,1,0xffc9b18b);
            auto cur=GetUICursor().GetCursorPosition();
            for(int i=0;i<12;i++){
                float x=popup.x+(i%6)*36,y=popup.y+(i/6)*36;
                box(x+1,y+1,34,34,cur.x>=x && cur.x<x+36 && cur.y>=y && cur.y<y+36?0xff916d3b:0xff262523);
            }
            UIRender->FlushPrimitive();
            for(int i=0;i<12;i++)icon(i,{popup.x+18+(i%6)*36,popup.y+18+(i/6)*36});
        }
        UI().PopScissor();
    }
};

// Local host UI. Player coordinates and stash data never enter discovery responses.
struct VisualEntity {
    int type=0;
    std::string id,name,team,login;
    double x=0,z=0;
};
struct VisualPanel {
    ULONG_PTR token=0;
    std::unique_ptr<Gdiplus::Image> image;
    RECT map{},side{};
    std::vector<VisualEntity> points;
    std::string level="l01_escape",picked,login;
    std::wstring message;
    int port=0,pendingPort=0;
    DWORD last=0,pid=0,pending=0,expected=0;
    bool layers[5]={true,true,true,true,true},move=false,drag=false,valid=false;
    POINT begin{},prev{};
    double x0=0,z0=0,x1=1,z1=1,zoom=1,dx=0,dy=0;
    VisualPanel(){Gdiplus::GdiplusStartupInput input;Gdiplus::GdiplusStartup(&token,&input,nullptr);}
    ~VisualPanel(){image.reset();if(token)Gdiplus::GdiplusShutdown(token);}
    std::wstring file(State& s,int p,LPCWSTR ext){
        return s.options.roster_folder+L"\\visual_"+std::to_wstring(p)+ext;
    }
    void reset(){zoom=1;dx=dy=0;move=false;}
    void load(State& s,std::string id){
        reset();level=id;points.clear();picked.clear();pid=0;port=0;last=0;valid=false;image.reset();
        try{for(auto& loc:read_cluster(s.options.service.cluster))if(loc.name==id)port=loc.port;}catch(...){message=L"Cluster unavailable";return;}
        wchar_t exe[4096]={};GetModuleFileNameW(nullptr,exe,4096);
        const auto dir=std::filesystem::path(exe).parent_path()/L"maps";
        auto base=dir/widen(level);
        std::ifstream bounds(base.wstring()+L".txt");
        if(!(bounds>>x0>>z0>>x1>>z1)||x1<=x0||z1<=z0){message=L"Нет границ карты";return;}
        valid=true;
        if(token && level!="l10u_bunker" && level!="l12u_sarcofag" && level!="l13u_warlab"){
            image.reset(Gdiplus::Image::FromFile((base.wstring()+L".png").c_str()));
            if(image && image->GetLastStatus()!=Gdiplus::Ok)image.reset();
        }
        message=L"Запрос данных…";
    }
    void poll(State& s){
        const DWORD now=GetTickCount();
        if(last&&now-last<750)return;
        if(!last&&!port)load(s,level);
        last=now;
        if(pending){
            unsigned proc,stamp,ok;
            std::ifstream ack(file(s,pendingPort,L".ack"));
            if((ack>>proc>>stamp>>ok)&&proc==expected&&stamp==pending){
                message=ok?L"Команда выполнена":L"Сервер отклонил команду";pending=0;
            }else if(now-pending>15000){pending=0;message=L"Нет ответа на команду";}
        }
        if(!valid||!port)return;
        std::ofstream watch(file(s,port,L".watch"));watch<<now;
        std::ifstream in(file(s,port,L".state"));
        std::string line;
        std::getline(in,line);auto head=split(line,'|');
        unsigned serverID=0,stamp=0;
        if(head.size()==3&&head[0]==level){
            serverID=strtoul(head[1].c_str(),nullptr,10);stamp=strtoul(head[2].c_str(),nullptr,10);
        }
        if(!serverID||now-stamp>6500){
            points.clear();pid=0;move=false;picked.clear();message=L"Нет свежих данных";return;
        }
        if(pid!=serverID){move=false;picked.clear();message=L"Локация в сети";}
        pid=serverID;points.clear();
        while(std::getline(in,line)&&points.size()<5000){
            auto a=split(line,'|');if(a.size()<7)continue;
            VisualEntity obj;obj.type=atoi(a[0].c_str());obj.id=a[1];obj.name=a[2];obj.team=a[3];
            if(obj.type<0||obj.type>4)continue;
            if(a.size()>7)obj.login=a[7];
            obj.x=strtod(a[4].c_str(),nullptr);obj.z=strtod(a[6].c_str(),nullptr);
            if(obj.x>=x0&&obj.x<=x1&&obj.z>=z0&&obj.z<=z1)points.push_back(obj);
        }
        if(!player()){picked.clear();move=false;}
    }
    VisualEntity* player(){
        for(auto& e:points)if(!e.type&&e.id==picked&&e.login==login)return &e;
        return nullptr;
    }
    double scale(){return zoom*std::min((map.right-map.left)/(x1-x0),(map.bottom-map.top)/(z1-z0));}
    double cx(){return (map.left+map.right)*.5+dx;}
    double cy(){return (map.top+map.bottom)*.5+dy;}
    POINT pos(double x,double z){return {LONG(cx()+(x-(x0+x1)*.5)*scale()),LONG(cy()-(z-(z0+z1)*.5)*scale())};}
    RECT button(State& s,int i){
        int step=std::min<int>(px(s,38),(side.bottom-side.top-px(s,12))/11);int y=side.top+px(s,6)+i*step;
        return {side.left+6,y,side.right-6,y+step-px(s,3)};
    }
    void draw(State& s,HDC dc){
        poll(s);
        map=s.content;map.right-=px(s,240);side=s.content;side.left=map.right+5;
        fill(dc,map,C_BG);fill(dc,side,C_SURFACE);
        int saved=SaveDC(dc);IntersectClipRect(dc,map.left,map.top,map.right,map.bottom);
        if(valid){
            POINT a=pos(x0,z1),b=pos(x1,z0);
            if(image){Gdiplus::Graphics graphics(dc);graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);graphics.DrawImage(image.get(),int(a.x),int(a.y),int(b.x-a.x),int(b.y-a.y));}
            else for(int i=0;i<20;i++){
                LONG x=a.x+(b.x-a.x)*i/20,y=a.y+(b.y-a.y)*i/20;
                fill(dc,{x,a.y,x+1,b.y},C_LINE);fill(dc,{a.x,y,b.x,y+1},C_LINE);
            }
            const COLORREF color[]={C_ACCENT,C_GREEN,C_TEXT,rgb(141,183,187),C_AMBER};
            for(int j=4;j>=0;--j)if(layers[j])for(auto& e:points)if(e.type==j){
                POINT p=pos(e.x,e.z);if(!PtInRect(&map,p))continue;
                int r=px(s,j?4:8);
                SelectObject(dc,GetStockObject(DC_BRUSH));SetDCBrushColor(dc,color[j]);
                SelectObject(dc,GetStockObject(BLACK_PEN));
                if(!j){
                    if(e.id==picked){SetDCBrushColor(dc,C_TEXT);Ellipse(dc,p.x-r-4,p.y-r-4,p.x+r+4,p.y+r+4);SetDCBrushColor(dc,C_AMBER);}
                    Ellipse(dc,p.x-r,p.y-r,p.x+r,p.y+r);
                    RECT tag{p.x+r+3,p.y-10,p.x+r+px(s,112),p.y+11};fill(dc,tag,C_BG);tag.left+=4;
                    text(dc,roster_display(e.name),tag,s.f_small,C_TEXT);
                }else if(j==1)PolygonTriangle(dc,p,r);
                else Rectangle(dc,p.x-r,p.y-r,p.x+r,p.y+r);
            }
        }
        RestoreDC(dc,saved);
        auto btn=[&](int i,std::wstring name,bool active){
            auto r=button(s,i);
            fill(dc,r,i==0?C_ACCENT:(i==6?C_BG:(i>6&&active?C_RAISED:C_SURFACE)));
            if(i>0&&i<6)fill(dc,{r.left,r.bottom-1,r.right,r.bottom},C_LINE);
            r.left+=px(s,10);r.right-=px(s,10);
            if(i>0&&i<6){
                const COLORREF dots[]={C_ACCENT,C_GREEN,C_TEXT,rgb(141,183,187),C_AMBER};
                auto split=name.find_last_of(L' ');
                text(dc,name.substr(split+1),r,s.f_bold,active?C_TEXT:C_DIM,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
                text(dc,name.substr(0,1),r,s.f_bold,active?dots[i-1]:C_DIM);
                name=name.substr(3,split-3);r.left+=px(s,21);r.right-=px(s,43);
            }
            text(dc,name,r,i==0||i==6?s.f_bold:s.f_ui,i==0?C_BG:i==6?C_ACCENT:active?C_TEXT:C_DIM);
        };
        btn(0,map_name(level)+L"   ▾",true);
        const wchar_t* labels[]={L"Игроки",L"Отряды",L"НПС",L"Тайники",L"Метки"};
        for(int i=0;i<5;i++){
            int n=0;for(auto& p:points)n+=p.type==i;
            btn(i+1,std::wstring(layers[i]?L"●  ":L"○  ")+labels[i]+L"   "+std::to_wstring(n),layers[i]);
        }
        auto p=player();
        btn(6,p?roster_display(p->name)+L" / "+team_title(p->team):L"Выберите игрока",false);
        btn(7,move?L"Отменить перенос":L"Переместить…",p!=nullptr);
        btn(8,L"Пси-шторм здесь…",pid!=0);
        btn(9,L"Вся карта",true);
        text(dc,move?L"Укажите точку на карте":message,button(s,10),s.f_small,C_TEXT);
    }
    static void PolygonTriangle(HDC dc,POINT p,int r){
        POINT triangle[]={{p.x,p.y-r-2},{p.x-r-2,p.y+r},{p.x+r+2,p.y+r}};Polygon(dc,triangle,3);
    }
    void choose(State& s){
        HMENU menu=CreatePopupMenu();std::vector<std::string> ids;
        try{for(auto& loc:read_cluster(s.options.service.cluster)){
            ids.push_back(loc.name);AppendMenuW(menu,MF_STRING,ids.size(),map_name(loc.name).c_str());
        }
        }catch(...){DestroyMenu(menu);message=L"Cluster unavailable";return;}
        POINT pt;GetCursorPos(&pt);int id=TrackPopupMenu(menu,TPM_RETURNCMD,pt.x,pt.y,0,s.hwnd,nullptr);
        DestroyMenu(menu);if(id>0&&size_t(id)<=ids.size())load(s,ids[id-1]);
    }
    void send(State& s,std::wstring title,std::string action){
        if(pending||!pid){message=L"Дождитесь ответа сервера";return;}
        auto original=pid;
        if(MessageBoxW(s.hwnd,title.c_str(),L"Lost Zone",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES||pid!=original)return;
        auto path=file(s,port,L".request");auto tmp=path+L".tmp";
        DWORD stamp=GetTickCount();std::ofstream stream(tmp);stream<<pid<<" "<<stamp<<" "<<level<<" "<<action;stream.close();
        if(!stream||!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){message=L"Ошибка записи команды";return;}
        pending=stamp;pendingPort=port;expected=pid;message=L"Ожидание сервера…";
    }
    bool input(State& s,UINT msg,WPARAM wp,LPARAM lp){
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(msg==WM_MOUSEWHEEL)ScreenToClient(s.hwnd,&p);
        if(msg==WM_MOUSEMOVE&&drag){
            dx+=p.x-prev.x;dy+=p.y-prev.y;prev=p;return true;
        }
        if(msg==WM_LBUTTONUP&&drag){
            drag=false;ReleaseCapture();
            if(abs(p.x-begin.x)+abs(p.y-begin.y)>4||!PtInRect(&map,p))return true;
            if(move&&player()){
                move=false;double x=(p.x-cx())/scale()+(x0+x1)*.5,z=(cy()-p.y)/scale()+(z0+z1)*.5;
                if(x<x0||x>x1||z<z0||z>z1)return true;
                send(s,L"Переместить "+roster_display(player()->name)+L" на карте «"+map_name(level)+L"»?", "move "+picked+" "+std::to_string(x)+" "+std::to_string(z)+" "+login);
                return true;
            }
            if(layers[0])for(auto& obj:points)if(!obj.type){
                auto q=pos(obj.x,obj.z);
                if(abs(p.x-q.x)<=px(s,10)&&abs(p.y-q.y)<=px(s,10)){picked=obj.id;login=obj.login;break;}
            }
            return true;
        }
        if(msg==WM_LBUTTONUP&&PtInRect(&side,p)){
            for(int i=0;i<=9;i++){
                auto r=button(s,i);if(!PtInRect(&r,p))continue;
                if(i==0)choose(s);
                if(i>=1&&i<=5){layers[i-1]=!layers[i-1];if(i==1){picked.clear();move=false;}}
                if(i==7&&player())move=!move;
                if(i==8)send(s,L"Начать пси-шторм только на локации «"+map_name(level)+L"»?", "psi");
                if(i==9)reset();break;
            }
            return true;
        }
        if(!PtInRect(&map,p))return false;
        if(msg==WM_LBUTTONDOWN){begin=prev=p;drag=true;SetCapture(s.hwnd);return true;}
        if(msg==WM_MOUSEWHEEL){
            double old=zoom;zoom=std::clamp(zoom*(GET_WHEEL_DELTA_WPARAM(wp)>0?1.2:.833333),1.,12.);
            dx+=(p.x-cx())*(1.-zoom/old);dy+=(p.y-cy())*(1.-zoom/old);return true;
        }
        return false;
    }
};
static VisualPanel& visual(){static VisualPanel v;return v;}

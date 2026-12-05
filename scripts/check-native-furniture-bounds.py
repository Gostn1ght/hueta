"""Actual local furniture collision box construction, with physics factory doubled."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
t=(root/'src/xrGame/InventoryBox.cpp').read_text(encoding='utf-8');body=t[t.index('\tLPCSTR section = cNameSect().c_str();'):t.index('\n\treturn TRUE;',t.index('\tLPCSTR section = cNameSect().c_str();'))]
source=r'''
#include <cassert>
#include <cmath>
#include <string>
using LPCSTR=const char*;
struct Fvector{float x=0,y=0,z=0;Fvector&set(float a,float b,float c){x=a;y=b;z=c;return *this;}void mul(float f){x*=f;y*=f;z*=f;}};
struct Fobb{struct Rotation{void identity(){}}m_rotate;Fvector m_halfsize,m_translate;};
bool active=true;namespace netcoop{bool enabled(){return active;}}
struct Settings{Fvector size,center;bool has_center=true,has_type=true;
 bool line_exist(LPCSTR,LPCSTR key){return std::string(key)=="bounding_box_origin"?has_center:has_type;}
 Fvector r_fvector3(LPCSTR,LPCSTR key){return std::string(key)=="bounding_box_size"?size:center;}
}settings;Settings*pSettings=&settings;
Fobb captured;unsigned builds=0;void*P_BuildStaticGeomShellBox(void*,void*,Fobb box){captured=box;++builds;return &captured;}
struct CInventoryBox{void*m_netcoop_solid=nullptr;std::string fixture_section="placeable_arti_display";const std::string&cNameSect(){return fixture_section;}void build();};
void CInventoryBox::build(){
'''+body+r'''
}
bool close(float a,float b){return std::fabs(a-b)<.00001f;}
int main(){
 settings.size.set(2.5715f,.841151f,1.89212f);settings.center.set(.008889f,.944653f,-.105933f);
 CInventoryBox display;display.build();assert(builds==1);
 assert(close(captured.m_halfsize.x,1.28575f)&&close(captured.m_halfsize.z,.94606f));
 assert(close(captured.m_translate.z,-.105933f));display.build();assert(builds==1);
 settings.size.set(1,.224155f,.655278f);CInventoryBox rack;rack.build();assert(builds==2);
 assert(close(captured.m_halfsize.x,.5f)&&close(captured.m_halfsize.z,.327639f));
 settings.has_center=false;CInventoryBox fallback;fallback.build();assert(close(captured.m_translate.y,.1120775f));
 active=false;CInventoryBox sp;sp.build();assert(!sp.m_netcoop_solid);
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only on GitHub Actions')
with TemporaryDirectory(prefix='furniture-bounds-')as temporary:
 p=Path(temporary);cpp=p/'bounds.cpp';exe=p/('bounds.exe'if os.name=='nt'else'bounds');cpp.write_text(source,encoding='utf-8')
 args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
 subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual furniture local collision dimensions/center, narrow rack footprint, repeat and SP gate; world transform delegated to physics factory')

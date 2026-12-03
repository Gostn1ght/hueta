"""CI-only actual capture direction/axes and actual engine orthonormal basis."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks must run on GitHub Actions')
root=Path(__file__).resolve().parents[1]
def method(path,signature):
    t=(root/path).read_text(encoding='utf-8');a=t.index(signature);b=t.index('{',a);depth=1;e=b+1
    while depth:depth+=(t[e]=='{')-(t[e]=='}');e+=1
    return t[a:e]
pull=method('src/xrPhysics/PHCapture.cpp','void CPHCapture::PullingUpdate()')
start=pull.index('if (!_valid(dir)');end=pull.index('if (dist < m_capture_distance)',start)
normalize=pull[start:end]
a=pull.index('dJointSetAMotorAxis(m_ajoint, 0, 1,');b=pull.index('//float hi=',a)
axes=pull[a:b]
basis=method('src/xrCore/_vector3d.h','IC static void generate_orthonormal_basis(')
basis=basis.replace('IC static','static').replace('_vector3<T>','Fvector').replace('T fInvLength;','float fInvLength;')
source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cfenv>
#include <limits>
#include <random>
constexpr float EPS=.00001f;
float _abs(float f){return std::abs(f);}float _sqrt(float f){return std::sqrt(f);}bool _valid(float f){return std::isfinite(f);}
struct Fvector{float x=0,y=0,z=0;void set(float a,float b,float c){x=a;y=b;z=c;}
 void crossproduct(const Fvector&a,const Fvector&b){set(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
 float dot(const Fvector&v)const{return x*v.x+y*v.y+z*v.z;}
'''+basis+r'''
};
bool _valid(const Fvector&v){return _valid(v.x)&&_valid(v.y)&&_valid(v.z);}
struct Motor{Fvector first,last;unsigned calls=0;};
void dJointSetAMotorAxis(Motor*m,int axis,int relative,float x,float y,float z){assert((axis==0&&relative==1)||(axis==2&&relative==2));
 if(axis==0)m->first={x,y,z};else m->last={x,y,z};++m->calls;}
struct Capture{float m_pull_distance=5,m_capture_distance=1;bool released=false,captured=false;Motor motor;Motor*m_ajoint=&motor;
 Fvector force;void Release(){released=true;}void update(Fvector dir){
'''+normalize+r'''
 if(dist<m_capture_distance){
'''+axes+r'''
 captured=true;
 }else force=dir;
 }};
void verify(Fvector v){Capture c;std::feclearexcept(FE_ALL_EXCEPT);c.update(v);
 assert(!c.released&&c.captured&&c.motor.calls==2);
 assert(_valid(c.motor.first)&&_valid(c.motor.last));
 assert(std::abs(c.motor.first.dot(c.motor.first)-1)<.00001f);
 assert(std::abs(c.motor.last.dot(c.motor.last)-1)<.00001f);
 assert(std::abs(c.motor.first.dot(c.motor.last))<.00001f);
 assert(!std::fetestexcept(FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW));}
int main(){
 verify({0,0,0});verify({EPS*.1f,0,0});
 for(int i=-1;i<=1;++i)for(int j=-1;j<=1;++j)for(int k=-1;k<=1;++k)verify({i*.2f,j*.2f,k*.2f});
 std::mt19937 random(67);std::uniform_real_distribution<float>d(-.4f,.4f);
 for(int i=0;i<20000;++i)verify({d(random),d(random),d(random)});
 Capture pulling;pulling.update({2,0,0});assert(!pulling.released&&!pulling.captured&&pulling.force.x==1);
 Capture distant;distant.update({6,0,0});assert(distant.released&&distant.motor.calls==0);
 for(float invalid:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
  Capture c;c.update({invalid,0,0});assert(c.released&&c.motor.calls==0);
  Capture setting;setting.m_pull_distance=invalid;setting.update({0,0,0});assert(setting.released);
 }
 // Finite huge deltas are rejected without squaring them as floats.
 Capture huge;std::feclearexcept(FE_ALL_EXCEPT);huge.update({1e30f,1e30f,0});assert(huge.released&&!std::fetestexcept(FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW));
 Capture large;large.m_pull_distance=2e30f;large.m_capture_distance=2e30f;
 std::feclearexcept(FE_ALL_EXCEPT);large.update({1e30f,0,0});assert(large.captured&&large.motor.first.x==1&&!std::fetestexcept(FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW));
 puts("PASS actual capture math/basis: coincident anchors, all octants,20000 directions, finite orthogonal unit Euler axes, distant/invalid targets and overflow-safe normalization");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'basis.cpp';exe=Path(tmp)/('basis.exe' if os.name=='nt' else 'basis')
    cpp.write_text(source,encoding='utf-8')
    command=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(command,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)

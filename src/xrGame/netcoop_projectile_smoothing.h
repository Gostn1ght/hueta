#pragma once
#include <cmath>
#include <algorithm>

namespace netcoop_projectile_smoothing
{
struct Vec { float x=0,y=0,z=0; };
inline Vec add(Vec a,Vec b){return{a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec sub(Vec a,Vec b){return{a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec mul(Vec a,float n){return{a.x*n,a.y*n,a.z*n};}
inline float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline bool valid(Vec a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
struct State
{
    Vec position,velocity,offset;
    bool ready=false;
    void reset(){*this=State();}
    Vec update(Vec target,Vec speed,Vec seed,float dt,bool new_sample)
    {
        if(!valid(target)||!valid(speed)||!valid(seed)||!std::isfinite(dt)||dt<0){reset();return target;}
        dt=(std::min)(dt,.1f);
        const float cap=(std::max)(3.f,std::sqrt(dot(speed,speed))*.35f);
        if(!ready){position=seed;velocity=speed;offset=sub(seed,target);ready=true;new_sample=true;}
        if(new_sample){
            const Vec predicted=add(position,mul(velocity,dt));offset=sub(predicted,target);
            if(dot(offset,offset)>cap*cap){position=target;velocity=speed;offset={};return target;}
        }
        offset=mul(offset,std::exp(-dt/.08f));
        Vec result=add(target,offset);
        // Late free-flight corrections cannot reverse an otherwise forward
        // segment; a real bounce/reversal is allowed by the velocity change.
        if(dot(speed,velocity)>0 && dot(speed,speed)>.01f){
            const float along=dot(sub(result,position),speed);
            if(along<0){result=add(result,mul(speed,-along/dot(speed,speed)));offset=sub(result,target);}
        }
        position=result;velocity=speed;return result;
    }
    void constrain(Vec actual,Vec target){position=actual;offset=sub(actual,target);}
};
}

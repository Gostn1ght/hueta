#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>
namespace netcoop_perf
{
struct Summary { double fps=0,ms=0,p95=0,idle_ms=0,active_ms=0;unsigned samples=0; };
class Window
{
    std::array<double,600> frames_{},idle_{};unsigned next_=0,count_=0;
public:
    void add(double ms,double idle){
        if(!std::isfinite(ms)||!std::isfinite(idle)||ms<=0||ms>60000||idle<0)return;
        frames_[next_]=ms;idle_[next_]=(std::min)(ms,idle);next_=(next_+1)%600;count_=(std::min)(count_+1,600u);
    }
    Summary summary()const{
        Summary out;out.samples=count_;if(!count_)return out;
        std::vector<double> ordered;ordered.reserve(count_);double sum=0,wait=0;
        for(unsigned i=0;i<count_;++i){sum+=frames_[i];wait+=idle_[i];ordered.push_back(frames_[i]);}
        std::sort(ordered.begin(),ordered.end());out.ms=sum/count_;out.fps=1000/out.ms;
        out.p95=ordered[(count_*95-1)/100];out.idle_ms=wait/count_;out.active_ms=(sum-wait)/count_;return out;
    }
};
inline bool valid_client(double fps,double ms,double p95){return std::isfinite(fps)&&std::isfinite(ms)&&std::isfinite(p95)&&fps>0&&fps<=2000&&ms>0&&ms<=60000&&p95>0&&p95<=60000;}
}

"""Compile the actual startup preset loader against archived-FS boundaries, CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

if os.environ.get("GITHUB_ACTIONS") != "true":
    raise SystemExit("Native checks run only in GitHub Actions")
root = Path(__file__).resolve().parents[1]
text = (root / "src/xrEngine/x_ray.cpp").read_text(encoding="utf-8")
start = text.index("static void apply_lost_zone_graphics()")
end = text.index("{", start) + 1
depth = 1
while depth:
    depth += (text[end] == "{") - (text[end] == "}")
    end += 1
method = text[start:end]
preset = (root / "scripts/netcoop-overlay/client/configs/netcoop/graphics_gamma.ltx").read_text(encoding="utf-8")
names = {s.split()[0].lower() for s in preset.splitlines() if s.strip() and not s.lstrip().startswith(";")}
assert not names & {"vid_mode", "vid_monitor", "rs_fullscreen", "rs_borderless", "rs_v_sync", "r__texture_lod"}
assert {"r2_mask_control", "ssfx_taa", "ssfx_sss", "ssfx_water"} <= names
source = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
using string_path=char[4096];using string64=char[64];using string16=char[16];using string1024=char[1024];
bool g_dedicated_server=false;
struct IReader {std::vector<std::string> lines;size_t at=0;bool eof(){return at>=lines.size();}
 void r_string(char* dst,size_t n){assert(!eof());std::snprintf(dst,n,"%s",lines[at++].c_str());}};
std::string saved;bool marked=false;
struct IWriter {void w_string(const char* s){saved=s;marked=true;}};
struct FileSystem {
 bool available=true,writable=true;unsigned preset_reads=0,closes=0,writes=0;
 void update_path(char* dst,const char* alias,const char* rel){assert(!std::strcmp(alias,"$app_data_root$"));std::snprintf(dst,4096,"app/%s",rel);}
 IReader* r_open(const char* name){assert(!std::strcmp(name,"app/lz_graphics_preset.txt"));return marked?new IReader{{saved},0}:nullptr;}
 IReader* r_open(const char* alias,const char* name){
  assert(!std::strcmp(alias,"$game_config$")&&!std::strcmp(name,"netcoop\\graphics_gamma.ltx"));++preset_reads;
  // There is no client/configs directory. Only the mounted role alias exists.
  return available?new IReader{{"r2_mask_control (1,1,1,1)","ssfx_sss (1,1,0,0)"},0}:nullptr;}
 void r_close(IReader* p){++closes;delete p;}
 IWriter* w_open(const char* name){assert(!std::strcmp(name,"app/lz_graphics_preset.txt"));++writes;return writable?new IWriter:nullptr;}
 void w_close(IWriter* p){delete p;}
} FS;
struct ConsoleBoundary {std::vector<std::string> commands;void Execute(const char* s){commands.push_back(s);}} console;
ConsoleBoundary* Console=&console;
template<size_t N>void xr_sprintf(char(&dst)[N],const char* format,int value){std::snprintf(dst,N,format,value);}
void Msg(const char*,int){}
void reset(){FS=FileSystem{};console.commands.clear();marked=false;saved.clear();g_dedicated_server=false;}
''' + method + r'''
int main(){
 reset();apply_lost_zone_graphics();assert(marked&&saved=="2"&&FS.preset_reads==1&&FS.closes==1);
 assert(console.commands.size()==3&&console.commands.back()=="cfg_save");
 apply_lost_zone_graphics();assert(FS.preset_reads==1&&console.commands.size()==3);
 reset();marked=true;saved="1";apply_lost_zone_graphics();assert(saved=="2"&&FS.closes==2&&FS.writes==1);
 reset();marked=true;saved="9";apply_lost_zone_graphics();assert(saved=="9"&&!FS.preset_reads&&console.commands.empty());
 reset();FS.available=false;apply_lost_zone_graphics();assert(!marked&&!FS.writes&&console.commands.empty());
 reset();FS.writable=false;apply_lost_zone_graphics();assert(!marked&&console.commands.size()==3);apply_lost_zone_graphics();assert(console.commands.size()==6);
 reset();g_dedicated_server=true;apply_lost_zone_graphics();assert(!FS.preset_reads&&!FS.writes&&console.commands.empty());
 std::puts("PASS actual archived graphics preset lookup, version migration, idempotency, absent config, write failure, dedicated exclusion and protected player display choices");
}
'''
with TemporaryDirectory(prefix="lz-graphics-preset-") as path:
    folder = Path(path)
    cpp = folder / "preset.cpp"
    exe = folder / ("preset.exe" if os.name == "nt" else "preset")
    cpp.write_text(source, encoding="utf-8")
    args = (["cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", str(cpp), "/Fe:"+str(exe)] if os.name == "nt"
            else ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", str(cpp), "-o", str(exe)])
    subprocess.run(args, cwd=folder, check=True)
    subprocess.run([str(exe)], cwd=folder, check=True, timeout=30)

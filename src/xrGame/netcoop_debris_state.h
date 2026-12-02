#pragma once
#include <string>
namespace netcoop_debris {
inline const char* marker() { return "\n[lostzone_debris_v1]\nsource = fragment\n"; }
inline bool marked(const std::string& ini) { return ini.find(marker()) != std::string::npos; }
inline void mark(std::string& ini) { if (!marked(ini)) ini += marker(); }
}

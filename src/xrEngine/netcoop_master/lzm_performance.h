#pragma once
#include <cmath>
#include <string>
#include <cwchar>

namespace lzm {
// Optional second status line: old servers remain readable. Reject samples
// from a previous process and stale files instead of showing zero as a result.
inline json performance_status(const std::string& text,unsigned pid,int64_t now) {
    if(!pid || text.size()>256*1024) return json();
    try {
        auto p=loads(text);
        if(!p.is_object() || p.value("schema",0)!=1 || p.value("pid",0u)!=pid ||
            p.value("updated",int64_t(0))<now-15 || p.value("updated",int64_t(0))>now+5) return json();
        return p;
    } catch(...) {return json();}
}
inline std::wstring performance_number(const json& p,const char* key) {
    if(!p.is_object() || !p.contains(key) || !p[key].is_number()) return L"\u2014";
    const double n=p[key].get<double>();
    if(!std::isfinite(n) || n<0 || n>60000) return L"\u2014";
    wchar_t text[48];std::swprintf(text,48,L"%.1f",n);return text;
}
}

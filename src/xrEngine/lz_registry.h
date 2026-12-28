#pragma once
#include <winhttp.h>
#include <fstream>
#include <string>
#include <future>
#pragma comment(lib,"winhttp.lib")
namespace lzreg {
inline std::string first(const std::wstring& path) {
    std::ifstream in(path.c_str());
    std::string v; in>>v; return v;
}
inline std::wstring host() {
    wchar_t exe[4096]={};
    auto n=GetModuleFileNameW(nullptr,exe,4096);
    if(!n||n>=4096)return {};
    std::wstring path(exe);
    auto h=first(path.substr(0,path.find_last_of(L"\\/")+1)+L"registry.host");
    if(h.size()>253||h.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.")!=std::string::npos)return {};
    return std::wstring(h.begin(),h.end());
}
struct Handle {
    HINTERNET h;
    ~Handle(){if(h)WinHttpCloseHandle(h);}
};
inline int request(const std::wstring& server,std::string& result,const std::string& key={},std::string body={}) {
    if(server.empty())return 0;
    Handle session{WinHttpOpen(L"LostZone/4",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0)};
    if(!session.h||!WinHttpSetTimeouts(session.h,2500,2500,2500,3500))return 0;
    Handle conn{WinHttpConnect(session.h,server.c_str(),443,0)};
    if(!conn.h)return 0;
    Handle req{WinHttpOpenRequest(conn.h,key.empty()?L"GET":L"POST",L"/v1/worlds",nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE)};
    DWORD disable=WINHTTP_DISABLE_REDIRECTS;
    if(!req.h||!WinHttpSetOption(req.h,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable)))return 0;
    if(!key.empty()){
        if(key.size()!=43||key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return 403;
        auto header=L"Authorization: Bearer "+std::wstring(key.begin(),key.end());
        if(!WinHttpAddRequestHeaders(req.h,header.c_str(),DWORD(-1),WINHTTP_ADDREQ_FLAG_ADD))return 0;
    }
    DWORD size=DWORD(body.size()),code=0,len=sizeof(code);
    if(!WinHttpSendRequest(req.h,nullptr,0,size?&body[0]:nullptr,size,size,0)||!WinHttpReceiveResponse(req.h,nullptr)||
       !WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&len,nullptr))return 0;
    if(code!=200||!key.empty())return int(code);
    auto start=GetTickCount();
    std::string data;
    while(GetTickCount()-start<6000){
        char buffer[8192];DWORD n=0;
        if(!WinHttpReadData(req.h,buffer,sizeof(buffer),&n)||data.size()+n>262144)return 0;
        if(!n){result.swap(data);return 200;}
        data.append(buffer,n);
    }
    return 0;
}
}

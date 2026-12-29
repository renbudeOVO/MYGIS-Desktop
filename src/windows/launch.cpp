// This small, statically linked launcher keeps the portable folder uncluttered and
// gives MYGIS its own Qt/GDAL environment without modifying system or user settings.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <cwchar>
#include "bundle.h"

namespace {
std::wstring quote(const std::wstring& value) {
    std::wstring out=L"\"";size_t slashes=0;
    for(auto ch:value) {
        if(ch==L'\\'){++slashes;continue;}
        if(ch==L'"')out.append(slashes*2+1,L'\\');
        else out.append(slashes,L'\\');
        slashes=0;out+=ch;
    }
    out.append(slashes*2,L'\\');
    return out+L"\"";
}
int error(const std::wstring& message,bool silent) {
    if(!silent)MessageBoxW(nullptr,message.c_str(),L"MYGIS 2.1",MB_OK|MB_ICONERROR);
    return 1;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    std::vector<wchar_t> path(32768);
    auto len=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!len||len>=path.size())return 2;
    std::wstring location(path.data(),len);
    int argc=0;
    LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return 2;
    bool diagnostics=argc>1&&!std::wcscmp(argv[1],L"--self-test");
    std::wstring parameters;
    for(int i=1;i<argc;++i)parameters+=L" "+quote(argv[i]);
    LocalFree(argv);
    auto base=location.substr(0,location.find_last_of(L'\\'));
    if(auto payload=FindResourceW(nullptr,MAKEINTRESOURCEW(411),MAKEINTRESOURCEW(10))) {
        try { base=bundle::prepare(payload,diagnostics).wstring(); }
        catch(const bundle::Failure& e) { return error(e.message,diagnostics); }
        catch(const std::exception&) {
            return error(L"无法准备运行库。请检查本地应用数据目录的写入权限和剩余空间，或使用 ZIP 版。",diagnostics);
        }
    }
    const auto app=base+L"\\app";
    const auto exe=app+L"\\MYGIS.exe";
    auto args=quote(exe)+parameters;
    for(auto* file:{L"MYGIS.exe",L"Qt6Core.dll",L"gdal.dll",L"plugins\\platforms\\qwindows.dll",L"share\\proj\\proj.db"}) {
        if(GetFileAttributesW((app+L"\\"+file).c_str())==INVALID_FILE_ATTRIBUTES)
            return error(std::wstring(L"缺少程序文件  ")+file+L"\n\n请先完整解压下载的文件，再双击 MYGIS.exe。\n请把 app 文件夹和启动程序放在一起。",diagnostics);
    }
    for(auto* key:{L"MYGIS_SDK",L"QT_PLUGIN_PATH",L"QT_QPA_PLATFORM_PLUGIN_PATH",L"QT_QPA_PLATFORM",
                   L"QT_STYLE_OVERRIDE",L"QT_QPA_PLATFORMTHEME",L"QML2_IMPORT_PATH",L"GDAL_SKIP",L"OGR_SKIP",
                   L"GDAL_CONFIG_FILE",L"GDAL_DRIVER_PATH",L"GDAL_DATA",L"PROJ_LIB",L"PROJ_DATA",L"PROJ_NETWORK",
                   L"PROJ_AUX_DB",L"GDAL_PAM_PROXY_DIR",L"QT_QPA_GENERIC_PLUGINS",L"QT_IM_MODULE",L"QT_QPA_FONTDIR"})
        SetEnvironmentVariableW(key,nullptr);
    SetEnvironmentVariableW(L"QT_PLUGIN_PATH",(app+L"\\plugins").c_str());
    SetEnvironmentVariableW(L"GDAL_DATA",(app+L"\\share\\gdal").c_str());
    SetEnvironmentVariableW(L"PROJ_DATA",(app+L"\\share\\proj").c_str());
    SetEnvironmentVariableW(L"GDAL_DRIVER_PATH",(app+L"\\gdalplugins").c_str());
    SetEnvironmentVariableW(L"PROJ_NETWORK",L"OFF");
    STARTUPINFOW startup{};startup.cb=sizeof(startup);
    PROCESS_INFORMATION child{};
    // Keep the caller's working directory so relative file arguments resolve correctly.
    if(!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&child)) {
        auto code=GetLastError();
        return error(L"无法启动程序。请检查文件是否完整，以及当前账户能否访问程序目录。\nWindows 错误号  "+std::to_wstring(code),diagnostics);
    }
    CloseHandle(child.hThread);
    const auto waited=WaitForSingleObject(child.hProcess,diagnostics?INFINITE:2400);
    DWORD result=0;
    if(waited==WAIT_OBJECT_0)GetExitCodeProcess(child.hProcess,&result);
    CloseHandle(child.hProcess);
    if(result && !diagnostics)return error(L"MYGIS 在启动时退出。请重新解压完整安装包。\n退出码  "+std::to_wstring(result),false);
    return static_cast<int>(result);
}


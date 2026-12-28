/* Explicit recovery for a Steam/manual launch that omitted the UI asset paths.
 * Resolve everything before starting the game; never patch a running process. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "launcher-guard.h"
#include "file_hash.h"
#include "startup.h"

static int join_path(wchar_t out[MAX_PATH],const wchar_t* root,const wchar_t* leaf) {
    wchar_t joined[MAX_PATH];
    if(wcslen(root)+wcslen(leaf)+2>MAX_PATH)return 0;
    swprintf(joined,MAX_PATH,L"%ls\\%ls",root,leaf);
    return iq_canonical_path(joined,out);
}
static int directory(const wchar_t* path) {
    DWORD attributes=GetFileAttributesW(path);
    return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_DIRECTORY);
}
static int append_argument(wchar_t* command,const wchar_t* argument) {
    /* All arguments here are validated file/directory paths, never shell code. */
    size_t n=wcslen(command),m=wcslen(argument);
    if(n+m+4>=32767||wcschr(argument,L'"')||(m&&argument[m-1]==L'\\'))return 0;
    swprintf(command+n,32767-n,L" \"%ls\"",argument);return 1;
}
static const char* mod_arguments(const wchar_t* mods,wchar_t* command) {
    wchar_t path[MAX_PATH],name[MAX_PATH];
    if(!join_path(path,mods,L"modlist.txt"))return "Mod path is too long.";
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE) {
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return "Cannot read mods/modlist.txt. Launch through your mod manager.";
        /* Without an enabled list, do not silently drop other asset mods. */
        if(!join_path(path,mods,L"*"))return "Mod path is too long.";
        WIN32_FIND_DATAW entry;HANDLE search=FindFirstFileW(path,&entry);
        if(search==INVALID_HANDLE_VALUE)return "Cannot inspect the mods folder.";
        int other=0;
        do {
            if((entry.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)&&wcscmp(entry.cFileName,L".")&&
               wcscmp(entry.cFileName,L"..")&&_wcsicmp(entry.cFileName,L"AutoFurniture"))other=1;
        }while(FindNextFileW(search,&entry));
        DWORD ended=GetLastError();FindClose(search);
        if(ended!=ERROR_NO_MORE_FILES)return "Cannot inspect all mod folders.";
        if(other)return "Other mod folders exist without an enabled mod list. Launch through your mod manager to preserve your selections.";
        if(!join_path(path,mods,L"AutoFurniture")||!append_argument(command,path))return "Mod path is too long.";
        return NULL;
    }
    char bytes[65537];DWORD size=GetFileSize(f,NULL),got=0;
    int ok=size<=65536&&ReadFile(f,bytes,size,&got,NULL)&&got==size;
    CloseHandle(f);
    if(!ok||memchr(bytes,0,size))return "Cannot read the enabled mod list as UTF-8 text. Launch through your mod manager.";
    int offset=size>=3&&!memcmp(bytes,"\xef\xbb\xbf",3)?3:0;
    wchar_t list[65537];int length=0;
    if(size>(DWORD)offset) {
        length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes+offset,(int)size-offset,list,65536);
        if(!length)return "The enabled mod list is not valid UTF-8. Launch through your mod manager.";
    }
    list[length]=0;int enabled=0;
    for(wchar_t* line=list;*line;) {
        wchar_t* end=wcschr(line,L'\n');if(end)*end=0;
        size_t n=wcslen(line);if(n&&line[n-1]==L'\r')line[--n]=0;
        if(n) {
            if(n>=MAX_PATH||!wcscmp(line,L".")||!wcscmp(line,L"..")||
               wcspbrk(line,L"\\/:*?\"<>|\r\t")||line[n-1]==L'.'||line[n-1]==L' ')
                return "Unsupported entry in mods/modlist.txt. Launch through your mod manager.";
            wcscpy(name,line);
            if(!join_path(path,mods,name)||!directory(path)||!append_argument(command,path))
                return "An enabled mod folder is missing, or the launch command is too long. Repair the mod list in your manager.";
            if(!_wcsicmp(name,L"AutoFurniture"))enabled++;
        }
        if(!end)break;line=end+1;
    }
    if(enabled!=1)return "Auto Furniture must appear once in the enabled mod list. Enable it in your manager's Load Order, then try again.";
    return NULL;
}
static const char* prepare_launch(const wchar_t* launcher,wchar_t* game,wchar_t* exe,wchar_t* command) {
    wchar_t assets[MAX_PATH],mods[MAX_PATH],dll[MAX_PATH],path[MAX_PATH],ini[MAX_PATH],setting[MAX_PATH];
    if(!iq_canonical_path(launcher,assets))return "Launcher path is too long.";
    wchar_t* slash=wcsrchr(assets,L'\\');if(!slash)return "Cannot locate the installed launcher.";*slash=0;
    if(!join_path(mods,assets,L"..")||!join_path(game,mods,L"..")||
       !join_path(exe,game,L"Mewgenics.exe")||!join_path(dll,mods,L"AutoFurniture.dll"))return "Install path is too long.";
    if(!iq_file_matches(exe,EXPECTED_SHA256))return "Place this launcher in the game's mods/AutoFurniture folder. Requires Mewgenics 1.1.21239 (Steam build 25143593).";
    if(!iq_file_matches(dll,EXPECTED_DLL_SHA256))return "The installed AutoFurniture.dll is missing or differs from this launcher. Reinstall the complete ZIP, with the DLL directly in mods.";
    if(!join_path(path,game,L"version.dll")||GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES)
        return "Install Mewjector API 3 or newer in the game folder first.";
    if(!join_path(ini,game,L"chainloader.ini"))return "Install path is too long.";
    if(!GetPrivateProfileIntW(L"Chainloader",L"Enabled",1,ini))return "Mewjector is disabled in chainloader.ini.";
    GetPrivateProfileStringW(L"Chainloader",L"MewtatorManifest",L"",setting,MAX_PATH,ini);
    if(setting[0])return "This installation uses a Mewtator manifest. Enable Auto Furniture and launch through Mewtator.";
    GetPrivateProfileStringW(L"Chainloader",L"ScanPath",L"mods",setting,MAX_PATH,ini);
    if(_wcsicmp(setting,L"mods"))return "The loader uses a custom ScanPath. Launch through your configured mod manager.";
    command[0]=0;
    if(!append_argument(command,exe))return "Game path is too long.";
    /* CommandLineToArgvW treats leading whitespace as an empty executable. */
    memmove(command,command+1,wcslen(command)*sizeof(wchar_t));
    wcscat(command,L" -modpaths");
    const char* error=mod_arguments(mods,command);if(error)return error;
    return startup_error(1,AutoFurnitureAssetStatusW(dll,command));
}
static int game_running(void) {
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return -1;
    PROCESSENTRY32W entry={.dwSize=sizeof(entry)};int found=0;
    if(!Process32FirstW(snapshot,&entry))found=-1;
    else {
        do {if(!_wcsicmp(entry.szExeFile,L"Mewgenics.exe")){found=1;break;}}while(Process32NextW(snapshot,&entry));
        if(!found&&GetLastError()!=ERROR_NO_MORE_FILES)found=-1;
    }
    CloseHandle(snapshot);return found;
}
static int start_game(const wchar_t* game,const wchar_t* exe,wchar_t* command) {
    STARTUPINFOW startup={.cb=sizeof(startup)};PROCESS_INFORMATION process={0};
    if(!CreateProcessW(exe,command,NULL,NULL,FALSE,0,NULL,game,&startup,&process))return 0;
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return 1;
}
#ifndef AF_LAUNCHER_TEST
int wmain(int argc,wchar_t** argv) {
    int check=argc==2&&!wcscmp(argv[1],L"--check");
    wchar_t launcher[MAX_PATH],game[MAX_PATH],exe[MAX_PATH],command[32767];
    DWORD n=GetModuleFileNameW(NULL,launcher,MAX_PATH);
    const char* error=argc>1&&!check?"Only --check is supported. Use your mod manager for custom launch options.":
        !n||n>=MAX_PATH?"Cannot locate the launcher.":prepare_launch(launcher,game,exe,command);
    if(!error&&!check) {
        /* Serialize launchers and refuse an existing game before opening saves. */
        HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\AutoFurnitureRecoveryLaunch");
        if(!mutex||GetLastError()==ERROR_ALREADY_EXISTS)error="Another recovery launcher is running.";
        else if(game_running()!=0)error="Close Mewgenics before using the recovery launcher.";
        else if(!start_game(game,exe,command))error="Windows could not start Mewgenics. Launch through your mod manager.";
        if(mutex)CloseHandle(mutex);
    }
    if(error) {
        fprintf(stderr,"%s\n",error);
        if(!check)MessageBoxA(NULL,error,"Auto Furniture",MB_OK|MB_ICONERROR);
        return 1;
    }
    if(check) {
        char utf8[131068];int size=WideCharToMultiByte(CP_UTF8,0,command,-1,utf8,sizeof(utf8),NULL,NULL);
        if(!size)return 1;puts(utf8);
    }
    return 0;
}
#endif

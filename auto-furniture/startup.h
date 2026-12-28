/* Release startup gate. Paths are compared as complete Windows arguments;
 * a substring match could activate a disabled mod or a different folder. */
#include <shellapi.h>

static int iq_canonical_path(const wchar_t* input,wchar_t* output) {
    DWORD n=GetFullPathNameW(input,MAX_PATH,output,NULL);
    if(!n || n>=MAX_PATH)return 0;
    for(DWORD i=0;i<n;i++)if(output[i]==L'/')output[i]=L'\\';
    while(n>3 && output[n-1]==L'\\')output[--n]=0;
    return 1;
}

enum IQAssetStatus {
    IQ_ASSETS_INVALID_PATH=0,
    IQ_ASSETS_READY=1,
    IQ_ASSETS_DISABLED=2,
    IQ_ASSETS_MISMATCHED=3,
    IQ_ASSETS_AMBIGUOUS=4,
    IQ_ASSETS_MISSING=5
};

static int iq_assets_status(const wchar_t* dll_path,const wchar_t* command) {
    wchar_t parent[MAX_PATH],sibling[MAX_PATH],actual[MAX_PATH];
    if(!dll_path || !command || !iq_canonical_path(dll_path,parent))return IQ_ASSETS_INVALID_PATH;
    wchar_t* slash=wcsrchr(parent,L'\\');
    if(!slash)return IQ_ASSETS_INVALID_PATH;
    /* Preserve a drive root's trailing separator. */
    if(slash==parent+2)slash[1]=0;else *slash=0;
    if(wcslen(parent)+20>=MAX_PATH)return IQ_ASSETS_INVALID_PATH;
    wcscpy(sibling,parent);wcscat(sibling,L"\\AutoFurniture");
    if(!iq_canonical_path(sibling,actual))return IQ_ASSETS_INVALID_PATH;
    wcscpy(sibling,actual);
    int argc=0,enabled=0,paths=0;
    wchar_t** argv=CommandLineToArgvW(command,&argc);
    if(!argv)return IQ_ASSETS_INVALID_PATH;
    for(int i=1;i<argc;i++) {
        if(!wcscmp(argv[i],L"-modpaths")) {paths=1;continue;}
        if(argv[i][0]==L'-') {paths=0;continue;}
        if(paths && argv[i][0] && iq_canonical_path(argv[i],actual)) {
            if(!_wcsicmp(parent,actual))enabled|=1;
            if(!_wcsicmp(sibling,actual))enabled|=2;
        }
    }
    LocalFree(argv);
    if(!enabled)return IQ_ASSETS_DISABLED;
    /* Never guess between two enabled copies of the UI assets. */
    if(enabled==3)return IQ_ASSETS_AMBIGUOUS;
    const wchar_t* root=enabled==1?parent:sibling;
    if(wcslen(root)+40>=MAX_PATH)return IQ_ASSETS_INVALID_PATH;
    wcscpy(actual,root);wcscat(actual,L"\\swfs\\auto_furniture.swf");
    if(GetFileAttributesW(actual)==INVALID_FILE_ATTRIBUTES)return IQ_ASSETS_MISSING;
    if(!iq_file_matches(actual,EXPECTED_UI_SHA256))return IQ_ASSETS_MISMATCHED;
    wcscpy(actual,root);wcscat(actual,L"\\swfs\\swflist.gon.append");
    if(GetFileAttributesW(actual)==INVALID_FILE_ATTRIBUTES)return IQ_ASSETS_MISSING;
    return iq_file_matches(actual,EXPECTED_APPEND_SHA256)?IQ_ASSETS_READY:IQ_ASSETS_MISMATCHED;
}

/* Log-only diagnostics: failed startup hides the in-game panel. */
static const char* startup_error(int executable_ok,int asset_status) {
    if(!executable_ok)return "Inactive: executable is unreadable or unsupported. Requires Mewgenics 1.1.21239 (Steam build 25143593).";
    switch(asset_status) {
        case IQ_ASSETS_READY:return NULL;
        case IQ_ASSETS_DISABLED:return "Inactive: UI asset folder is not enabled in -modpaths. Enable Auto Furniture in your manager and launch through it; see README for manual setup.";
        case IQ_ASSETS_MISSING:return "Inactive: UI files are missing or inaccessible. Reinstall the complete Auto Furniture ZIP, including its swfs folder.";
        case IQ_ASSETS_MISMATCHED:return "Inactive: UI files are unreadable or do not match this DLL. Reinstall the DLL and asset folder together from the same Auto Furniture ZIP.";
        case IQ_ASSETS_AMBIGUOUS:return "Inactive: both DLL-adjacent asset folders are enabled. Keep one Auto Furniture installation and enable only its asset folder.";
        default:return "Inactive: cannot resolve the DLL or asset path. Check the install path and launch arguments; paths must be shorter than 260 characters.";
    }
}

__declspec(dllexport) int AutoFurnitureValidateAssetsW(const wchar_t* dll_path,const wchar_t* command) {
    return iq_assets_status(dll_path,command)==IQ_ASSETS_READY;
}

__declspec(dllexport) int AutoFurnitureAssetStatusW(const wchar_t* dll_path,const wchar_t* command) {
    return iq_assets_status(dll_path,command);
}

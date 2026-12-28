/* Exercise the real CreateProcess path with this harmless argument recorder. */
#define AF_LAUNCHER_TEST
#include "launcher.c"
#include <assert.h>
#ifdef NDEBUG
#error Launcher checks require assertions
#endif

int wmain(int argc,wchar_t** argv) {
    assert(argc>=3);
    if(!wcscmp(argv[1],L"--hold")) {
        FILE* ready=_wfopen(argv[2],L"wb");assert(ready);fclose(ready);
        while(GetFileAttributesW(argv[2])!=INVALID_FILE_ATTRIBUTES)Sleep(20);
        return 0;
    }
    if(!wcscmp(argv[1],L"--running"))return game_running()==1?0:1;
    if(!wcscmp(argv[1],L"--record")) {
        FILE* file=_wfopen(argv[2],L"wb");assert(file);
        wchar_t cwd[MAX_PATH];assert(GetCurrentDirectoryW(MAX_PATH,cwd));
        assert(fwrite(cwd,sizeof(wchar_t),wcslen(cwd)+1,file)==wcslen(cwd)+1);
        for(int i=3;i<argc;i++)assert(fwrite(argv[i],sizeof(wchar_t),wcslen(argv[i])+1,file)==wcslen(argv[i])+1);
        assert(!fclose(file));return 0;
    }
    assert(argc==4&&!wcscmp(argv[1],L"--spawn"));
    wchar_t command[32767]=L"",game[MAX_PATH],exe[MAX_PATH],scratch[32767];
    assert(prepare_launch(L"Z:\\missing\\launcher.exe",game,exe,scratch));
    assert(game_running()>=0);
    assert(append_argument(command,argv[0]));
    memmove(command,command+1,wcslen(command)*sizeof(wchar_t));
    wcscat(command,L" --record");
    assert(append_argument(command,argv[3]));
    assert(append_argument(command,L"space and \u00f1 & literal %PATH%"));
    assert(append_argument(command,L"-modpaths"));
    assert(start_game(argv[2],argv[0],command));
    return 0;
}

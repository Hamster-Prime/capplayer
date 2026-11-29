// Launch the real GUI and close it cleanly without requiring physical devices.
#include <windows.h>
#include <cstdio>
struct Search {DWORD pid; HWND root=nullptr;};
BOOL CALLBACK findRoot(HWND h,LPARAM lp){
    auto& s=*reinterpret_cast<Search*>(lp);DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    if(s.pid==pid){wchar_t cls[128]{};GetClassNameW(h,cls,128);
        if(!wcscmp(cls,L"CapPlayer.Main")&&IsWindowVisible(h)){s.root=h;return FALSE;}}
    return TRUE;
}
int wmain(int argc,wchar_t**argv){
    if(argc!=2)return 2;
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(argv[1],nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))return 3;
    Search s{pi.dwProcessId};
    const ULONGLONG deadline=GetTickCount64()+20000;
    while(!s.root&&GetTickCount64()<deadline&&WaitForSingleObject(pi.hProcess,100)==WAIT_TIMEOUT)
        EnumWindows(findRoot,reinterpret_cast<LPARAM>(&s));
    DWORD rc=1;
    if(s.root){
        Sleep(1500); // allow first MF enumeration and status update
        PostMessageW(s.root,WM_KEYDOWN,VK_F2,0);
        Sleep(300);
        HWND settings=FindWindowExW(nullptr,nullptr,L"CapPlayer.Overlay",L"CapPlayer · 设置");
        if(settings)PostMessageW(settings,WM_CLOSE,0,0);
        PostMessageW(s.root,WM_CLOSE,0,0);
        if(WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0){
            GetExitCodeProcess(pi.hProcess,&rc);if(!settings)rc=7;
        }
    }
    if(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT)TerminateProcess(pi.hProcess,8);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    if(rc==0)puts("PASS: CapPlayer UI startup, settings, close");
    else std::printf("GUI test failed, code %lu\n",rc);
    return (int)rc;
}

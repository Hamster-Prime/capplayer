#include "ui.h"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <iterator>
#include <map>
#include <utility>

namespace capui {
namespace {
constexpr COLORREF surface=RGB(23,27,33),
    muted=RGB(170,182,196), mint=RGB(98,227,185);
// Settings window: dark surfaces matching the player, one accent.
constexpr COLORREF sBg=RGB(18,21,26), sSide=RGB(13,16,20), sCard=RGB(27,32,39), sCardLine=RGB(40,47,56),
    sField=RGB(36,42,50), sFieldLine=RGB(58,67,78), sText=RGB(234,239,245), sMuted=RGB(146,158,172),
    sAccentInk=RGB(9,34,27), sStatus=RGB(176,222,206);
constexpr wchar_t rootClass[]=L"CapPlayer.Main", panelClass[]=L"CapPlayer.Overlay", videoClass[]=L"CapPlayer.Surface";
constexpr wchar_t dockClass[]=L"CapPlayer.Dock";
constexpr ULONGLONG idleMs=2900;
constexpr int titleHeight=38, cornerDiameter=26;
// Settings geometry in DIP. Content cards span [cardX, cardX+cardW).
constexpr int formW=820, formH=584, sideW=200, cardX=224, cardW=572, innerX=240, innerW=540, fieldX=336, footerY=524;
constexpr int pageCount=4;
enum Id { Shot=101, Record, Sr, Flow, Mute, VolDown, VolUp, Full, Settings, Original,
    Dev=201, Mode, Profile, SwitchProfile, Rescan, Osd, Info, Input, Output, Exclusive, Level, Night,
    Volume, Delay, AudioState, Quality, Target, AutoCrop, Raw, Pixel, Cover, Left, Top, Right, Bottom,
    Brightness, Contrast, Gamma, Apply, Cancel, Folder, EdgeAA, QualityNote, FgBackend,
    TabDev=301, TabVideo, TabPicture, TabAudio };
const Id dockIds[]={Shot,Record,Sr,Flow,Mute,VolDown,VolUp,Full,Settings};
const wchar_t* dockTitles[]={L"截图",L"录制",L"超分",L"补帧",L"声音",L"−",L"＋",L"全屏",L"设置"};
const int dockWidths[]={61,64,68,68,70,42,42,63,64};
const Id toggleIds[]={Osd,Info,AutoCrop,Raw,Pixel,Cover,EdgeAA,Exclusive,Level,Night};
// Owner-drawn button kinds (low byte of GWLP_USERDATA); 0x100 = sits on a card.
enum ButtonKind { BtnSecondary=0, BtnPrimary=1, BtnNav=2, BtnToggle=3 };
constexpr LONG_PTR onCard=0x100;
// Painted text styles of the settings form.
enum TextStyle { TxTitle, TxSub, TxHeader, TxLabel, TxNote, TxSmall, TxStatus };

HFONT makeFont(int px, bool bold) {
    return CreateFontW(-px,0,0,0,bold?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
}
std::wstring number(double v, int precision=1) {
    wchar_t b[64]{}; std::swprintf(b,std::size(b),L"%.*f",precision,v); return b;
}
void fill(HDC dc,RECT rect,COLORREF color) {
    SetDCBrushColor(dc,color); FillRect(dc,&rect,(HBRUSH)GetStockObject(DC_BRUSH));
}
void draw(HDC dc,HFONT f,COLORREF color,RECT rect,const std::wstring& s,UINT flags=DT_LEFT|DT_SINGLELINE|DT_VCENTER) {
    HGDIOBJ old=SelectObject(dc,f); SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,s.c_str(),(int)s.size(),&rect,flags|DT_NOPREFIX|((flags&DT_WORDBREAK)?0:DT_END_ELLIPSIS)); SelectObject(dc,old);
}
void roundRegion(HWND h,int w,int ht,int r) {
    HRGN rg=CreateRoundRectRgn(0,0,w+1,ht+1,r,r); if(rg && !SetWindowRgn(h,rg,TRUE))DeleteObject(rg);
}
void pill(HDC dc,RECT r,COLORREF color){
    auto oldP=SelectObject(dc,GetStockObject(NULL_PEN)),oldB=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,color);
    int d=r.bottom-r.top;RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,d,d);
    SelectObject(dc,oldP);SelectObject(dc,oldB);
}
// Rounded rectangle with an optional 1px outline (CLR_INVALID = none).
void panel(HDC dc,RECT r,int diameter,COLORREF body,COLORREF line=CLR_INVALID){
    HPEN pen=line==CLR_INVALID?nullptr:CreatePen(PS_SOLID,1,line);
    auto oldP=SelectObject(dc,pen?(HGDIOBJ)pen:GetStockObject(NULL_PEN));
    auto oldB=SelectObject(dc,GetStockObject(body==CLR_INVALID?HOLLOW_BRUSH:DC_BRUSH));
    if(body!=CLR_INVALID)SetDCBrushColor(dc,body);
    RoundRect(dc,r.left,r.top,r.right+(pen?0:1),r.bottom+(pen?0:1),diameter,diameter);
    SelectObject(dc,oldP);SelectObject(dc,oldB);if(pen)DeleteObject(pen);
}
int windowDpi(HWND h){
    // Windows 10 1607+; keep the player loadable on earlier Windows 10.
    using Fn=UINT(WINAPI*)(HWND);
    static auto query=(Fn)GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow");
    if(query){auto dpi=query(h);if(dpi)return int(dpi);}
    HDC dc=GetDC(h);int dpi=dc?GetDeviceCaps(dc,LOGPIXELSX):96;if(dc)ReleaseDC(h,dc);
    return dpi;
}
void dwmAttribute(HWND h,DWORD attribute,DWORD value){
    HMODULE dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dwm)return;
    using Fn=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
    auto fn=(Fn)GetProcAddress(dwm,"DwmSetWindowAttribute");
    if(fn)fn(h,attribute,&value,sizeof(value));
    FreeLibrary(dwm);
}
void disableSystemOutline(HWND h){
    // Windows 11 can still add a DWM-colored border outside WM_NCPAINT.
    // DWMWA_BORDER_COLOR / DWMWA_COLOR_NONE; other releases ignore the hint.
    dwmAttribute(h,34,0xfffffffeu);
}
void darkCaption(HWND h){
    // DWMWA_USE_IMMERSIVE_DARK_MODE (20; 19 before Windows 10 20H1) and a
    // caption colour that continues the form. Unsupported releases ignore it.
    dwmAttribute(h,20,TRUE);dwmAttribute(h,19,TRUE);
    dwmAttribute(h,35,sSide);dwmAttribute(h,34,sCardLine);
}
void setText(HWND h,const std::wstring& s) { if(h)SetWindowTextW(h,s.c_str()); }
std::wstring getText(HWND h) {
    int n=GetWindowTextLengthW(h);std::wstring s(size_t(n+1),L'\0');
    int used=GetWindowTextW(h,s.data(),n+1);s.resize(used);return s;
}
void choose(HWND h,int index) { SendMessageW(h,CB_SETCURSEL,index,0); }
int selected(HWND h) { return (int)SendMessageW(h,CB_GETCURSEL,0,0); }
void item(HWND h,const wchar_t* name) {SendMessageW(h,CB_ADDSTRING,0,(LPARAM)name);}
using Devices=std::vector<std::pair<std::wstring,std::wstring>>;
void fillList(HWND h,const Devices& list,const std::wstring& key,const wchar_t* empty) {
    if(!h)return;
    SendMessageW(h,CB_RESETCONTENT,0,0);item(h,empty);int current=0;
    for(size_t i=0;i<list.size();++i){item(h,list[i].second.c_str());if(!key.empty()&&list[i].first==key)current=(int)i+1;}
    choose(h,current);
}
std::wstring selectedId(HWND h,const Devices& list) {
    int n=selected(h)-1;return n>=0 && (size_t)n<list.size()?list[n].first:L"";
}
// 24-unit line glyphs for the settings navigation, no icon font dependency.
void navGlyph(HDC dc,int index,int x,int y,int size,int stroke,COLORREF fg){
    auto xx=[&](int n){return x+MulDiv(n,size,24);};
    auto yy=[&](int n){return y+MulDiv(n,size,24);};
    auto line=[&](int x1,int y1,int x2,int y2){MoveToEx(dc,xx(x1),yy(y1),nullptr);LineTo(dc,xx(x2),yy(y2));};
    HPEN pen=CreatePen(PS_SOLID,std::max(1,stroke),fg);
    auto oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    switch(index){
    case 0: // capture source: a display on a stand
        RoundRect(dc,xx(2),yy(3),xx(22),yy(17),MulDiv(4,size,24),MulDiv(4,size,24));
        line(12,17,12,21);line(7,21,17,21);break;
    case 1: // enhancement: frame with an enlarging arrow
        Rectangle(dc,xx(2),yy(8),xx(15),yy(21));line(9,14,21,3);line(14,3,21,3);line(21,3,21,10);break;
    case 2: // picture adjustment: crop marks
        line(6,2,6,18);line(6,18,22,18);line(2,6,18,6);line(18,6,18,22);break;
    default: // audio: speaker and wave
        line(2,9,6,9);line(6,9,12,4);line(12,4,12,20);line(12,20,6,15);line(6,15,2,15);line(2,15,2,9);
        line(16,8,19,12);line(19,12,16,16);break;
    }
    SelectObject(dc,oldPen);SelectObject(dc,oldBrush);DeleteObject(pen);
}
}

struct Window::Impl {
    Window& win;
    HFONT textFont=nullptr,strongFont=nullptr,titleFont=nullptr,smallFont=nullptr;
    HFONT formFont=nullptr,formStrong=nullptr,formSmall=nullptr,formTitle=nullptr,formHeader=nullptr;
    HBRUSH bgBrush=CreateSolidBrush(sBg),fieldBrush=CreateSolidBrush(sField);
    HWND empty=nullptr, toast=nullptr;
    HWND tooltip=nullptr;
    Devices inputs,outputs;
    std::vector<std::pair<int,std::wstring>> modes;
    std::vector<HWND> pages[pageCount];
    struct FormControl{HWND h;int x,y,w,height;bool strong;};
    std::vector<FormControl> formControls;
    // Painted (non-window) parts of the form, in DIP. page -1 = every page.
    struct FormText{int page,x,y,w,h;std::wstring s;TextStyle style;int id;};
    struct FormBox{int page,x,y,w,h;bool field;int id;};
    std::vector<FormText> formTexts;
    std::vector<FormBox> formBoxes;
    std::map<int,bool> toggles;
    int focusedField=0;
    static inline WNDPROC comboBase=nullptr;
    int formDpi=96;
    std::array<RECT,std::size(dockIds)> hit{};
    int page=0, hover=-1, captionHover=-1, captionPressed=-1, dpi=96;
    bool sync=false, movingOrSizing=false, overControls=false, animations=true;
    int dockPressed=-1;
    ULONGLONG fadeStart=0;
    POINT lastMouse{LONG_MIN,LONG_MIN};
    ULONGLONG leftControls=0, expireToast=0;
    std::wstring toastMessage;
    explicit Impl(Window& w):win(w){}
    ~Impl(){
        for(HFONT f:{textFont,strongFont,titleFont,smallFont,formFont,formStrong,formSmall,formTitle,formHeader})DeleteObject(f);
        DeleteObject(bgBrush);DeleteObject(fieldBrush);
    }
    int px(int v) const {return MulDiv(v,dpi,96);}
    HWND ctrl(int id) const {return GetDlgItem(win.settings_,id);}
    void initFonts(int newDpi){
        dpi=newDpi>0?newDpi:96;
        auto oldFont=textFont,oldStrong=strongFont,oldTitle=titleFont,oldSmall=smallFont;
        textFont=makeFont(px(14),false);strongFont=makeFont(px(14),true);titleFont=makeFont(px(23),true);smallFont=makeFont(px(12),false);
        DeleteObject(oldFont);DeleteObject(oldStrong);DeleteObject(oldTitle);DeleteObject(oldSmall);
    }
    void layoutDock(){
        RECT c{};GetClientRect(win.menu_,&c);
        int total=0;for(int v:dockWidths)total+=v;
        int x=px(15), avail=(int)c.right-2*x, accumulated=0;
        for(size_t i=0;i<hit.size();++i){int start=accumulated;accumulated+=dockWidths[i];
            hit[i]={x+avail*start/total,px(4),x+avail*accumulated/total,c.bottom-px(4)};}
        roundRegion(win.menu_,c.right,c.bottom,c.bottom);
        if(tooltip)for(size_t i=0;i<hit.size();++i){
            TOOLINFOW t{};t.cbSize=sizeof(t);t.hwnd=win.menu_;t.uId=dockIds[i];t.rect=hit[i];
            SendMessageW(tooltip,TTM_NEWTOOLRECTW,0,(LPARAM)&t);
        }
    }
    bool rounded() const {return !win.fullscreen_&&!IsZoomed(win.root_);}
    void shapeShell(int w,int h) {
        const int d=rounded()?px(cornerDiameter):0;
        if(d)roundRegion(win.root_,w,h,d);
        else SetWindowRgn(win.root_,nullptr,TRUE);
        // One shaped child paints the hover title AND thin perimeter, leaving the
        // D3D host entirely untouched in the interior.
        const int b=std::max(1,px(1));
        HRGN shell=d?CreateRoundRectRgn(0,0,w+1,h+1,d,d):CreateRectRgn(0,0,w,h);
        HRGN inner=d?CreateRoundRectRgn(b,b,w-b+1,h-b+1,d-2*b,d-2*b):CreateRectRgn(b,b,w-b,h-b);
        HRGN below=CreateRectRgn(0,px(titleHeight),w,h);
        if(shell&&inner&&below){
            CombineRgn(inner,inner,below,RGN_AND);CombineRgn(shell,shell,inner,RGN_DIFF);
            if(SetWindowRgn(win.title_,shell,TRUE))shell=nullptr;
        }
        DeleteObject(shell);DeleteObject(inner);DeleteObject(below);
    }
    int edgeAt(POINT screen)const {
        if(!rounded())return HTCLIENT;
        RECT r{};GetWindowRect(win.root_,&r);
        int b=std::max(4,px(6));bool l=screen.x<r.left+b,t=screen.y<r.top+b;
        bool rr=screen.x>=r.right-b,bb=screen.y>=r.bottom-b;
        if(t)return l?HTTOPLEFT:rr?HTTOPRIGHT:HTTOP;
        if(bb)return l?HTBOTTOMLEFT:rr?HTBOTTOMRIGHT:HTBOTTOM;
        return l?HTLEFT:rr?HTRIGHT:HTCLIENT;
    }
    RECT captionButton(int index)const {
        RECT c{};GetClientRect(win.title_,&c);
        int edge=c.right-px(7),step=px(42);
        return {edge-(3-index)*step,px(4),edge-(2-index)*step,px(titleHeight-3)};
    }
    int captionAt(POINT p)const {
        for(int k=0;k<3;++k){auto r=captionButton(k);if(PtInRect(&r,p))return k;}
        return -1;
    }
    int indexAt(POINT p)const{
        for(size_t i=0;i<hit.size();++i)if(PtInRect(&hit[i],p))return(int)i;
        return -1;
    }
    void updateVisibility(){
        bool live=win.status_.live;
        ShowWindow(empty,live?SW_HIDE:SW_SHOWNOACTIVATE);
        ShowWindow(win.osd_,live&&!movingOrSizing&&(win.options_.persistentInfo||(win.options_.showOsd&&win.menuVisible_))?SW_SHOWNOACTIVATE:SW_HIDE);
    }
    void drawGlyph(HDC dc,int id,RECT slot,COLORREF fg){
        // Device-independent 24-unit glyphs, no symbol-font or icon-pack dependency.
        const int size=px(19);int x=(slot.left+slot.right-size)/2,y=slot.top+px(4);
        auto xx=[&](int n){return x+MulDiv(n,size,24);};
        auto yy=[&](int n){return y+MulDiv(n,size,24);};
        auto line=[&](int x1,int y1,int x2,int y2){MoveToEx(dc,xx(x1),yy(y1),nullptr);LineTo(dc,xx(x2),yy(y2));};
        auto rect=[&](int l,int t,int r,int b){Rectangle(dc,xx(l),yy(t),xx(r),yy(b));};
        auto oval=[&](int l,int t,int r,int b){Ellipse(dc,xx(l),yy(t),xx(r),yy(b));};
        HPEN pen=CreatePen(PS_SOLID,std::max(1,px(2)),fg);
        auto oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
        switch(id){
        case Shot:rect(2,6,23,21);line(6,6,8,3);line(8,3,15,3);line(15,3,18,6);oval(8,8,17,17);break;
        case Record:
            oval(2,2,22,22);SetDCBrushColor(dc,fg);SelectObject(dc,GetStockObject(DC_BRUSH));
            if(win.status_.recording)rect(8,8,16,16);else oval(7,7,17,17);break;
        case Sr:rect(2,4,20,21);line(7,16,21,2);line(14,2,21,2);line(21,2,21,9);break;
        case Flow:
            if(win.status_.flowOverloaded){ // circular "retry" arrow
                Arc(dc,xx(3),yy(3),xx(21),yy(21),xx(21),yy(9),xx(14),yy(3));
                line(21,3,21,9);line(21,9,15,9);
            }else {line(2,5,10,12);line(10,12,2,19);line(10,5,18,12);line(18,12,10,19);line(21,5,21,19);}
            break;
        case Mute:
            line(2,9,6,9);line(6,9,12,4);line(12,4,12,20);line(12,20,6,15);line(6,15,2,15);line(2,15,2,9);
            if(win.options_.mute){line(16,8,23,16);line(23,8,16,16);}else {line(16,8,19,12);line(19,12,16,16);}
            break;
        case VolDown:case VolUp:line(3,12,21,12);if(id==VolUp)line(12,3,12,21);break;
        case Full:for(int i=0;i<2;++i)for(int j=0;j<2;++j){
            int a=i?22:2,b=j?21:3;line(a,b,i?15:9,b);line(a,b,a,j?14:10);}break;
        case Settings:
            line(3,5,22,5);line(3,12,22,12);line(3,19,22,19);
            SetDCBrushColor(dc,fg);SelectObject(dc,GetStockObject(DC_BRUSH));
            rect(6,2,9,9);rect(16,9,19,16);rect(8,16,11,23);break;
        }
        SelectObject(dc,oldPen);SelectObject(dc,oldBrush);DeleteObject(pen);
    }
    void paintOsd(HDC dc,RECT c){
        const auto& s=win.status_;
        fill(dc,c,RGB(10,13,16));
        RECT body=c;panel(dc,body,px(13),RGB(19,24,30),RGB(52,62,73));
        // Header: accent dot, title and a recording chip.
        RECT dot{px(15),px(16),px(23),px(24)};pill(dc,dot,s.live?mint:muted);
        draw(dc,strongFont,RGB(240,244,248),{px(31),px(9),c.right-px(100),px(31)},L"视频信息");
        if(s.recording){
            RECT chip{c.right-px(86),px(10),c.right-px(12),px(30)};pill(dc,chip,RGB(118,34,40));
            draw(dc,smallFont,RGB(255,214,208),chip,L"●  录制中",DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        }
        RECT rule{px(14),px(37),c.right-px(14),px(37)+std::max(1,px(1))};fill(dc,rule,RGB(40,49,58));
        // Each metric gets its own row: a long algorithm name must not push
        // the latency value off a narrow player.
        auto detail=s.algorithm.empty()?std::wstring(L"无超分 / 无补帧"):s.algorithm;
        if(s.flowActive && s.targetFps>0)detail+=L" · "+std::to_wstring(s.targetFps)+L" Hz";
        const std::pair<const wchar_t*,std::wstring> rows[]={
            {L"画面",s.mode},
            {L"帧率",L"采集 "+number(s.sourceFps)+L"  ·  呈现 "+number(s.presentFps)+L"  ·  新补帧 "+number(s.generatedFps)+L" fps"},
            {L"增强",detail},
            {L"延迟",L"约 "+number(s.videoDelayMs)+L" ms  ·  视频链路参考，非端到端"}};
        int y=px(43);
        for(size_t k=0;k<std::size(rows);++k){
            draw(dc,smallFont,RGB(128,141,156),{px(16),y,px(58),y+px(22)},rows[k].first);
            const bool warn=k==2&&s.flowOverloaded;
            draw(dc,k==0?strongFont:textFont,warn?RGB(255,196,128):k==0?RGB(244,247,249):RGB(196,206,217),
                 {px(58),y,c.right-px(14),y+px(22)},rows[k].second);
            y+=px(22);
        }
    }
    void paintEmpty(HDC dc,RECT c){
        const auto& s=win.status_;
        fill(dc,c,RGB(10,13,16));
        panel(dc,c,px(18),surface,RGB(52,62,73));
        // Icon tile
        RECT tile{px(22),px(24),px(22)+px(44),px(24)+px(44)};panel(dc,tile,px(12),RGB(30,52,48));
        navGlyph(dc,0,tile.left+px(10),tile.top+px(10),px(24),std::max(1,px(2)),mint);
        const int x=px(82);
        draw(dc,smallFont,mint,{x,px(20),c.right-px(18),px(38)},L"CAPPLAYER  ·  采集监看");
        draw(dc,titleFont,RGB(242,245,249),{x,px(38),c.right-px(18),px(72)},L"等待视频信号");
        draw(dc,textFont,muted,{x,px(76),c.right-px(20),px(128)},
             s.message.empty()?L"连接采集卡，或打开设置选择视频设备。":s.message,DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL);
        RECT rule{px(22),px(138),c.right-px(22),px(138)+std::max(1,px(1))};fill(dc,rule,RGB(42,50,59));
        // Keyboard hints as quiet key caps.
        int hx=px(22);const int top=px(148),bottom=px(170);
        for(auto [key,what]:{std::pair{L"F2",L"设置"},std::pair{L"F11",L"全屏"},std::pair{L"双击",L"切换全屏"}}){
            SIZE sz{};HGDIOBJ old=SelectObject(dc,smallFont);GetTextExtentPoint32W(dc,key,(int)wcslen(key),&sz);SelectObject(dc,old);
            RECT cap{hx,top,hx+sz.cx+px(14),bottom};panel(dc,cap,px(8),RGB(37,44,53),RGB(58,67,78));
            draw(dc,smallFont,RGB(220,228,236),cap,key,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            HGDIOBJ old2=SelectObject(dc,smallFont);GetTextExtentPoint32W(dc,what,(int)wcslen(what),&sz);SelectObject(dc,old2);
            draw(dc,smallFont,muted,{cap.right+px(6),top,cap.right+px(6)+sz.cx+px(2),bottom},what);
            hx=cap.right+px(6)+sz.cx+px(18);
        }
    }
    void paint(HWND h){
        PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT c;GetClientRect(h,&c);
        if(h==win.settings_){paintSettings(dc,c);EndPaint(h,&ps);return;}
        const auto& o=win.options_;const auto& s=win.status_;
        if(h==win.title_){
            fill(dc,c,RGB(70,84,94));
            RECT bar{px(1),px(1),c.right-px(1),px(titleHeight)};fill(dc,bar,surface);
            RECT accent{px(14),px(13),px(18),px(25)};pill(dc,accent,mint);
            RECT label{px(28),0,captionButton(0).left,px(titleHeight)};
            draw(dc,strongFont,RGB(239,244,249),label,getText(win.root_));
            auto oldB=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
            auto oldP=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,RGB(233,239,245));
            for(int k=0;k<3;++k){
                RECT r=captionButton(k);if(captionHover==k)pill(dc,r,k==2?RGB(176,57,62):RGB(54,65,77));
                int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2,b=px(5);
                if(k==1){
                    Rectangle(dc,x-b,y-b,x+b+1,y+b+1);
                    if(IsZoomed(win.root_)||win.fullscreen_){MoveToEx(dc,x-b+2,y-b-2,nullptr);LineTo(dc,x+b+2,y-b-2);LineTo(dc,x+b+2,y+b-1);}
                }else {
                    MoveToEx(dc,x-b,k?y-b:y,nullptr);LineTo(dc,x+b+1,k?y+b+1:y);
                    if(k){MoveToEx(dc,x+b,y-b,nullptr);LineTo(dc,x-b-1,y+b+1);}
                }
            }
            SelectObject(dc,oldP);SelectObject(dc,oldB);
        }else if(h==win.menu_){
            fill(dc,c,RGB(62,74,84));RECT inside=c;
            InflateRect(&inside,-px(1),-px(1));pill(dc,inside,surface);
            for(size_t i=0;i<hit.size();++i){
                RECT r=hit[i];bool active=(dockIds[i]==Record&&s.recording)||(dockIds[i]==Sr&&s.srActive)||(dockIds[i]==Flow&&s.flowActive)||(dockIds[i]==Mute&&o.mute);
                const bool warn=dockIds[i]==Flow&&s.flowOverloaded;
                // Separate capture, enhancement, audio and window actions
                // into quiet groups; use color *and* label/state for selection.
                if(i==2||i==4||i==7){
                    RECT rule{r.left,c.bottom/2-px(9),r.left+std::max(1,px(1)),c.bottom/2+px(9)};
                    fill(dc,rule,RGB(58,69,80));
                }
                bool pressed=(int)i==dockPressed&&(int)i==hover;
                if(active||warn||(int)i==hover){
                    auto over=r;InflateRect(&over,-px(3),-px(1));
                    pill(dc,over,pressed?RGB(63,80,88):warn?RGB(78,56,30):active?RGB(33,64,58):RGB(45,55,65));
                }
                if(pressed)OffsetRect(&r,0,px(1));
                std::wstring label=dockTitles[i];
                if(dockIds[i]==Record&&s.recording)label=L"停止";
                if(warn)label=L"重试";
                if(dockIds[i]==Mute)label=o.mute?L"已静音":(L"音量 "+std::to_wstring((int)std::lround(o.volume*100)));
                if(dockIds[i]==Full&&win.fullscreen_)label=L"还原";
                if(dockIds[i]==Mute && r.right-r.left<px(65))label=o.mute?L"静音":std::to_wstring((int)std::lround(o.volume*100))+L"%";
                if(dockIds[i]==VolDown)label=L"减";
                if(dockIds[i]==VolUp)label=L"加";
                auto fg=warn?RGB(255,196,128):active?(dockIds[i]==Record?RGB(255,161,146):mint):RGB(236,241,246);
                drawGlyph(dc,dockIds[i],r,fg);
                RECT caption=r;caption.top=r.top+px(25);
                draw(dc,textFont,fg,caption,label,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            }
        }else if(h==win.osd_){
            paintOsd(dc,c);
        }else if(h==empty){
            paintEmpty(dc,c);
        }else if(h==toast){
            fill(dc,c,RGB(10,13,16));panel(dc,c,px(13),RGB(29,37,46),RGB(56,68,80));
            RECT bar{px(10),px(15),px(14),c.bottom-px(15)};pill(dc,bar,mint);
            RECT text=c;text.left+=px(24);text.right-=px(14);
            // Centre one or two lines vertically.
            RECT measure=text;HGDIOBJ old=SelectObject(dc,strongFont);
            DrawTextW(dc,toastMessage.c_str(),(int)toastMessage.size(),&measure,DT_CENTER|DT_WORDBREAK|DT_EDITCONTROL|DT_CALCRECT|DT_NOPREFIX);
            SelectObject(dc,old);
            const int hgt=std::min<int>(measure.bottom-measure.top,text.bottom-text.top);
            text.top=(c.bottom-hgt)/2;text.bottom=text.top+hgt;
            draw(dc,strongFont,RGB(245,247,250),text,toastMessage,DT_CENTER|DT_WORDBREAK|DT_EDITCONTROL);
        }else fill(dc,c,sBg);
        EndPaint(h,&ps);
    }

    // ---------------------------------------------------------------- settings
    int fp(int v)const{return MulDiv(v,formDpi,96);}
    RECT fr(int x,int y,int w,int h)const{return {fp(x),fp(y),fp(x+w),fp(y+h)};}
    bool visibleOn(int p)const{return p<0||p==page;}
    void paintSettings(HDC target,RECT c){
        // Double-buffered: the form is repainted on every page switch.
        HDC dc=CreateCompatibleDC(target);HBITMAP bmp=CreateCompatibleBitmap(target,c.right,c.bottom);
        auto oldBmp=SelectObject(dc,bmp);
        fill(dc,c,sBg);
        fill(dc,{0,0,fp(sideW),c.bottom},sSide);
        fill(dc,{fp(sideW),0,fp(sideW)+std::max(1,fp(1)),c.bottom},sCardLine);
        fill(dc,{fp(cardX),fp(footerY),fp(cardX+cardW),fp(footerY)+std::max(1,fp(1))},sCardLine);
        for(const auto& b:formBoxes){
            if(!visibleOn(b.page))continue;
            RECT r=fr(b.x,b.y,b.w,b.h);
            if(b.field)panel(dc,r,fp(8),sField,focusedField==b.id?mint:sFieldLine);
            else panel(dc,r,fp(14),sCard,sCardLine);
        }
        for(const auto& t:formTexts){
            if(!visibleOn(t.page)||t.s.empty())continue;
            RECT r=fr(t.x,t.y,t.w,t.h);
            switch(t.style){
            case TxTitle:draw(dc,formTitle,sText,r,t.s);break;
            case TxSub:draw(dc,formFont,sMuted,r,t.s);break;
            case TxHeader:draw(dc,formHeader,sText,r,t.s);break;
            case TxLabel:draw(dc,formFont,RGB(206,214,224),r,t.s);break;
            case TxSmall:draw(dc,formSmall,sMuted,r,t.s);break;
            case TxNote:draw(dc,formSmall,sMuted,r,t.s,DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL);break;
            case TxStatus:{
                RECT dot{r.left,r.top+fp(6),r.left+fp(8),r.top+fp(14)};pill(dc,dot,mint);
                r.left+=fp(16);draw(dc,formSmall,sStatus,r,t.s,DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL);break;
            }
            }
        }
        BitBlt(target,0,0,c.right,c.bottom,dc,0,0,SRCCOPY);
        SelectObject(dc,oldBmp);DeleteObject(bmp);DeleteDC(dc);
    }
    void text(int x,int y,int w,int h,const std::wstring& s,TextStyle style,int id=0){
        formTexts.push_back({page,x,y,w,h,s,style,id});
    }
    void setFormText(int id,const std::wstring& s){
        for(auto& t:formTexts)if(t.id==id&&t.s!=s){
            t.s=s;RECT r=fr(t.x,t.y,t.w,t.h);if(win.settings_)InvalidateRect(win.settings_,&r,FALSE);
        }
    }
    void card(int y,int h,const wchar_t* title){
        formBoxes.push_back({page,cardX,y,cardW,h,false,0});
        if(title&&*title)text(innerX,y+12,innerW,24,title,TxHeader);
    }
    void pageHeader(const wchar_t* title,const wchar_t* subtitle){
        text(cardX,18,cardW,32,title,TxTitle);text(cardX,52,cardW,22,subtitle,TxSub);
    }
    void formControl(HWND c,int x,int y,int w,int h,bool strong){
        formControls.push_back({c,x,y,w,h,strong});if(page>=0)pages[page].push_back(c);
        SendMessageW(c,WM_SETFONT,(WPARAM)(strong?formStrong:formFont),TRUE);
    }
    void sizeCombos(){
        for(auto& c:formControls){
            wchar_t cls[16]{};GetClassNameW(c.h,cls,16);
            if(wcscmp(cls,L"ComboBox")!=0)continue;
            SendMessageW(c.h,CB_SETITEMHEIGHT,(WPARAM)-1,fp(30)-6);
            SendMessageW(c.h,CB_SETITEMHEIGHT,0,fp(26));
        }
    }
    void fitSettings(int physicalDpi,RECT anchor,bool center){
        // Scale this modeless tool independently: the player and the form can
        // live on different monitors and open edits must survive the move.
        MONITORINFO mi{sizeof(mi)};
        if(!GetMonitorInfoW(MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST),&mi))return;
        RECT frame{};
        auto style=(DWORD)GetWindowLongPtrW(win.settings_,GWL_STYLE),ex=(DWORD)GetWindowLongPtrW(win.settings_,GWL_EXSTYLE);
        using Fn=BOOL(WINAPI*)(LPRECT,DWORD,BOOL,DWORD,UINT);
        static auto adjust=(Fn)GetProcAddress(GetModuleHandleW(L"user32.dll"),"AdjustWindowRectExForDpi");
        if(adjust)adjust(&frame,style,FALSE,ex,physicalDpi);else AdjustWindowRectEx(&frame,style,FALSE,ex);
        int ncW=frame.right-frame.left,ncH=frame.bottom-frame.top;
        const auto& work=mi.rcWork;
        // Keep Apply/Cancel on screen even on a small or high-scaling display.
        int next=std::max(1,std::min({physicalDpi,int((work.right-work.left-ncW)*96/formW),
                                                  int((work.bottom-work.top-ncH)*96/formH)}));
        if(next!=formDpi||!formFont){
            formDpi=next;
            HFONT old[]={formFont,formStrong,formSmall,formTitle,formHeader};
            formFont=makeFont(fp(14),false);formStrong=makeFont(fp(14),true);formSmall=makeFont(fp(13),false);
            formTitle=makeFont(fp(22),true);formHeader=makeFont(fp(15),true);
            for(auto &c:formControls){
                SetWindowPos(c.h,nullptr,fp(c.x),fp(c.y),fp(c.w),fp(c.height),SWP_NOZORDER|SWP_NOACTIVATE);
                SendMessageW(c.h,WM_SETFONT,(WPARAM)(c.strong?formStrong:formFont),TRUE);
            }
            sizeCombos();
            for(HFONT f:old)DeleteObject(f);
            InvalidateRect(win.settings_,nullptr,FALSE);
        }
        int w=fp(formW)+ncW,h=fp(formH)+ncH;
        int x=center?(anchor.left+anchor.right-w)/2:anchor.left;
        int y=center?(anchor.top+anchor.bottom-h)/2:anchor.top;
        x=std::clamp(x,int(work.left),std::max<int>(work.left,work.right-w));
        y=std::clamp(y,int(work.top),std::max<int>(work.top,work.bottom-h));
        SetWindowPos(win.settings_,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    HWND button(const wchar_t* label,int id,int x,int y,int w,int h,LONG_PTR kind){
        HWND b=CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            fp(x),fp(y),fp(w),fp(h),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
        if(b){SetWindowLongPtrW(b,GWLP_USERDATA,kind);formControl(b,x,y,w,h,(kind&0xff)==BtnPrimary);}
        return b;
    }
    void toggle(int id,const wchar_t* label,int x,int y,int w){
        toggles[id]=false;button(label,id,x,y,w,28,BtnToggle|onCard);
    }
    void label(const wchar_t* s,int x,int y,int w){text(x,y,w,30,s,TxLabel);}
    HWND edit(int id,const wchar_t* initial,int x,int y,int w){
        // Borderless edit inside a painted, rounded field (focus = accent ring).
        formBoxes.push_back({page,x,y,w,30,true,id});
        HWND e=CreateWindowExW(0,L"EDIT",initial,WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            fp(x+10),fp(y+5),fp(w-20),fp(20),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
        if(e)formControl(e,x+10,y+5,w-20,20,false);
        return e;
    }
    HWND combo(int id,int x,int y,int w,int dropHeight=300){
        HWND c=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,
            fp(x),fp(y),fp(w),fp(dropHeight),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
        if(!c)return c;
        // Paint the closed field ourselves so it matches the edits on every
        // Windows release; the drop-down list is coloured via WM_CTLCOLORLISTBOX.
        auto previous=(WNDPROC)SetWindowLongPtrW(c,GWLP_WNDPROC,(LONG_PTR)comboProc);
        if(!comboBase)comboBase=previous;
        formControl(c,x,y,w,dropHeight,false);
        return c;
    }
    static LRESULT CALLBACK comboProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        auto owner=reinterpret_cast<Window*>(GetWindowLongPtrW(GetParent(h),GWLP_USERDATA));
        if(!comboBase)return DefWindowProcW(h,msg,wp,lp);
        if(owner&&owner->impl_){
            auto& i=*owner->impl_;
            switch(msg){
            case WM_ERASEBKGND:return 1;
            case WM_PAINT:{
                PAINTSTRUCT ps;HDC target=BeginPaint(h,&ps);RECT c;GetClientRect(h,&c);
                HDC dc=CreateCompatibleDC(target);HBITMAP bmp=CreateCompatibleBitmap(target,c.right,c.bottom);
                auto oldBmp=SelectObject(dc,bmp);
                fill(dc,c,sCard);
                const bool hot=GetFocus()==h||SendMessageW(h,CB_GETDROPPEDSTATE,0,0);
                panel(dc,c,i.fp(8),sField,hot?mint:sFieldLine);
                std::wstring value;int n=(int)SendMessageW(h,CB_GETCURSEL,0,0);
                if(n>=0){
                    int len=(int)SendMessageW(h,CB_GETLBTEXTLEN,n,0);
                    if(len>0){value.resize(size_t(len)+1);SendMessageW(h,CB_GETLBTEXT,n,(LPARAM)value.data());value.resize(wcslen(value.c_str()));}
                }
                RECT t=c;t.left+=i.fp(10);t.right-=i.fp(30);
                draw(dc,i.formFont,IsWindowEnabled(h)?sText:sMuted,t,value);
                const int cx=c.right-i.fp(16),cy=(c.top+c.bottom)/2,a=i.fp(4);
                HPEN pen=CreatePen(PS_SOLID,std::max(1,i.fp(2)-1),sMuted);auto oldPen=SelectObject(dc,pen);
                MoveToEx(dc,cx-a,cy-a/2,nullptr);LineTo(dc,cx,cy+a/2);LineTo(dc,cx+a+1,cy-a/2-1);
                SelectObject(dc,oldPen);DeleteObject(pen);
                BitBlt(target,0,0,c.right,c.bottom,dc,0,0,SRCCOPY);
                SelectObject(dc,oldBmp);DeleteObject(bmp);DeleteDC(dc);
                EndPaint(h,&ps);return 0;
            }
            case WM_SETFOCUS:case WM_KILLFOCUS:case CB_SETCURSEL:case CB_RESETCONTENT:case WM_ENABLE:{
                auto r=CallWindowProcW(comboBase,h,msg,wp,lp);InvalidateRect(h,nullptr,FALSE);return r;
            }
            }
        }
        return CallWindowProcW(comboBase,h,msg,wp,lp);
    }
    bool drawButton(const DRAWITEMSTRUCT& d){
        if(d.CtlType!=ODT_BUTTON)return false;
        const int id=int(d.CtlID);
        const auto tag=GetWindowLongPtrW(d.hwndItem,GWLP_USERDATA);
        const int kind=int(tag&0xff);
        const bool pressed=(d.itemState&ODS_SELECTED)!=0,focus=(d.itemState&ODS_FOCUS)&&!(d.itemState&ODS_NOFOCUSRECT);
        HDC dc=d.hDC;RECT r=d.rcItem;
        fill(dc,r,kind==BtnNav?sSide:(tag&onCard)?sCard:sBg);
        const auto label=getText(d.hwndItem);
        if(kind==BtnNav){
            const bool current=id==TabDev+page;
            if(current||pressed)panel(dc,r,fp(10),current?RGB(31,38,46):RGB(24,29,35));
            if(current)pill(dc,{r.left+fp(2),r.top+fp(10),r.left+fp(5),r.bottom-fp(10)},mint);
            const int size=fp(18);
            navGlyph(dc,id-TabDev,r.left+fp(16),(r.top+r.bottom-size)/2,size,std::max(1,fp(2)-(current?0:1)),current?mint:sMuted);
            RECT t=r;t.left+=fp(46);draw(dc,current?formStrong:formFont,current?sText:RGB(178,188,200),t,label);
            if(focus)panel(dc,r,fp(10),CLR_INVALID,RGB(90,110,120));
        }else if(kind==BtnToggle){
            const bool on=toggles[id];
            RECT track{r.left+fp(1),(r.top+r.bottom)/2-fp(9),r.left+fp(37),(r.top+r.bottom)/2+fp(9)};
            if(on)pill(dc,track,pressed?RGB(76,196,158):mint);
            else panel(dc,track,track.bottom-track.top,pressed?RGB(48,56,66):sField,sFieldLine);
            const int k=fp(12),ky=(track.top+track.bottom-k)/2,kx=on?track.right-fp(3)-k:track.left+fp(3);
            pill(dc,{kx,ky,kx+k,ky+k},on?sAccentInk:RGB(176,186,198));
            if(focus){RECT ring=track;InflateRect(&ring,fp(3),fp(3));panel(dc,ring,ring.bottom-ring.top,CLR_INVALID,RGB(150,232,204));}
            RECT t=r;t.left=track.right+fp(12);draw(dc,formFont,sText,t,label);
        }else{
            const bool primary=kind==BtnPrimary;
            const COLORREF body=primary?(pressed?RGB(76,196,158):mint):(pressed?RGB(38,45,54):RGB(46,54,65));
            panel(dc,r,fp(10),body,primary?CLR_INVALID:sFieldLine);
            if(focus){RECT ring=r;InflateRect(&ring,-fp(2),-fp(2));panel(dc,ring,fp(8),CLR_INVALID,primary?sAccentInk:RGB(150,232,204));}
            draw(dc,primary?formStrong:formFont,primary?sAccentInk:sText,r,label,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }
        return true;
    }
    void switchPage(int next){
        page=std::clamp(next,0,pageCount-1);
        for(int i=0;i<pageCount;++i){
            for(HWND h:pages[i]) ShowWindow(h,i==page?SW_SHOW:SW_HIDE);
            InvalidateRect(ctrl(TabDev+i),nullptr,FALSE);
        }
        InvalidateRect(win.settings_,nullptr,FALSE);
    }
    void createSettings(){
        RECT owner{};GetWindowRect(win.root_,&owner);
        HWND tab=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,panelClass,L"CapPlayer · 设置",
            WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,(owner.left+owner.right)/2,(owner.top+owner.bottom)/2,100,100,win.root_,nullptr,win.instance_,&win);
        if(!tab)return;
        win.settings_=tab;darkCaption(tab);
        formTexts.clear();formBoxes.clear();formControls.clear();for(auto& p:pages)p.clear();
        fitSettings(windowDpi(tab),owner,true);
        // Shared chrome: sidebar navigation and footer actions.
        page=-1;
        text(24,20,sideW-36,32,L"设置",TxTitle);
        text(24,54,sideW-36,20,L"CapPlayer 采集卡播放器",TxSmall);
        const wchar_t* sections[pageCount]={L"设备与配置",L"画面增强",L"画面调整",L"声音与同步"};
        for(int i=0;i<pageCount;++i)button(sections[i],TabDev+i,12,96+i*46,sideW-24,40,BtnNav);
        text(24,formH-40,sideW-36,20,L"本地处理 · 不联网",TxSmall);
        text(cardX,footerY+14,300,32,L"Esc 取消  ·  Enter 应用",TxSmall);
        button(L"取消",Cancel,cardX+cardW-196,footerY+14,88,32,BtnSecondary);
        button(L"应用并关闭",Apply,cardX+cardW-100,footerY+14,100,32,BtnPrimary);

        page=0;
        pageHeader(L"设备与配置",L"选择采集卡、输入模式和 HDMI 源档案。");
        card(88,210,L"信号源");
        label(L"视频设备",innerX,132,90);combo(Dev,fieldX,132,innerX+innerW-fieldX);
        label(L"采集模式",innerX,170,90);combo(Mode,fieldX,170,innerX+innerW-fieldX);
        label(L"配置档名",innerX,208,90);edit(Profile,L"默认",fieldX,208,196);
        SendMessageW(ctrl(Profile),EM_SETLIMITTEXT,64,0);
        button(L"切换 / 新建档",SwitchProfile,fieldX+206,207,124,32,BtnSecondary|onCard);
        button(L"刷新设备",Rescan,innerX+innerW-104,207,104,32,BtnSecondary|onCard);
        text(innerX,248,innerW,40,L"采集设备会自动匹配并恢复上次的配置。若只更换同一张采集卡背后的 HDMI 源，驱动可能无法区分；请手动切换档名（如 Switch、电视盒子）。",TxNote);
        card(310,110,L"视频信息");
        toggle(Osd,L"悬停控件时显示视频信息",innerX,350,innerW);
        toggle(Info,L"常显视频信息（不展开工具栏）",innerX,380,innerW);
        card(432,68,nullptr);
        text(innerX,444,380,24,L"截图与录制",TxHeader);
        text(innerX,468,400,20,L"保存在所选本地目录；首次保存时询问，之后按时间戳命名。",TxSmall);
        button(L"保存目录…",Folder,innerX+innerW-104,450,104,32,BtnSecondary|onCard);

        page=1;
        pageHeader(L"画面增强",L"超分辨率与补帧都在本机实时运行，新档案默认关闭。");
        card(88,124,L"超分辨率");
        label(L"算法",innerX,132,90);combo(Quality,fieldX,132,innerX+innerW-fieldX);
        text(innerX,170,innerW,36,L"",TxNote,QualityNote);
        card(224,186,L"补帧");
        label(L"补帧算法",innerX,268,90);HWND fg=combo(FgBackend,fieldX,268,innerX+innerW-fieldX,180);
        item(fg,L"FlowFuse · 块匹配光流");item(fg,L"RIFE 4.26 · 本地 DirectML");
        label(L"目标刷新率",innerX,306,90);HWND t=combo(Target,fieldX,306,200);
        for(auto v:{L"关闭",L"60 Hz",L"120 Hz",L"144 Hz",L"240 Hz"})item(t,v);
        text(fieldX+214,306,innerX+innerW-fieldX-214,30,L"实际不超过显示器刷新率",TxSmall);
        text(innerX,346,innerW,58,L"前视约 1 帧（30 fps 时约 33 ms）＋计算时间。RIFE 离线完整版已含模型；推理跟不上或组件缺失时自动改用 FlowFuse 并提示。过载暂停后点底栏「重试」即可再次开启。",TxNote);

        page=2;
        pageHeader(L"画面调整",L"显示方式、裁切微调与色彩。按 O 可随时对比原画。");
        card(88,146,L"显示方式");
        toggle(AutoCrop,L"自动去黑边",innerX,132,264);toggle(Raw,L"原始画面（不裁切）",innerX+276,132,innerW-276);
        toggle(Pixel,L"整数倍缩放",innerX,162,264);toggle(Cover,L"等比铺满（可裁边）",innerX+276,162,innerW-276);
        toggle(EdgeAA,L"平滑斜边（仅 1:1；原画 / 整数缩放除外）",innerX,192,innerW);
        card(246,112,L"裁切微调（像素）");
        text(innerX,282,innerW,22,L"正值向内收，负值退回检测边界之外。",TxSmall);
        const wchar_t* edges[]={L"左",L"上",L"右",L"下"};
        for(int i=0;i<4;++i){label(edges[i],innerX+i*136,312,26);edit(Left+i,L"0",innerX+28+i*136,312,100);}
        card(370,90,L"色彩");
        const wchar_t* tones[]={L"亮度",L"对比度",L"伽马"};const int toneIds[]={Brightness,Contrast,Gamma};
        const wchar_t* toneDefaults[]={L"0.00",L"1.00",L"1.00"};
        for(int i=0;i<3;++i){label(tones[i],innerX+i*184,414,56);edit(toneIds[i],toneDefaults[i],innerX+58+i*184,414,104);}

        page=3;
        pageHeader(L"声音与同步",L"监听设备、音频处理与声画同步。");
        card(88,128,L"设备");
        label(L"采集音频",innerX,132,90);combo(Input,fieldX,132,innerX+innerW-fieldX);
        label(L"播放设备",innerX,170,90);combo(Output,fieldX,170,innerX+innerW-fieldX);
        card(228,86,L"处理");
        toggle(Exclusive,L"WASAPI 独占播放",innerX,270,186);
        toggle(Level,L"响度均衡",innerX+196,270,150);
        toggle(Night,L"夜间动态压缩",innerX+356,270,innerW-356);
        card(326,132,L"音量与同步");
        label(L"音量（%）",innerX,368,84);edit(Volume,L"45",innerX+86,368,84);
        label(L"手动同步微调（ms）",innerX+196,368,150);edit(Delay,L"0",innerX+350,368,90);
        text(innerX,408,innerW,40,L"自动补偿基于视频链路的延迟估计，不是端到端测量。正值增加音频延时，负值减少已有补偿，最低为 0 ms。",TxNote);
        text(cardX+4,468,cardW-8,44,L"",TxStatus,AudioState);
        sizeCombos();
        page=0;syncForm();switchPage(0);
    }
    void setToggle(int id,bool value){
        toggles[id]=value;if(HWND h=ctrl(id))InvalidateRect(h,nullptr,FALSE);
    }
    bool toggled(int id){return toggles[id];}
    static bool isToggle(int id){return std::find(std::begin(toggleIds),std::end(toggleIds),id)!=std::end(toggleIds);}
    void syncModes(){
        HWND h=ctrl(Mode);if(!h)return;
        SendMessageW(h,CB_RESETCONTENT,0,0);item(h,L"自动（优先适合游玩的模式）");
        int n=0;for(size_t i=0;i<modes.size();++i){item(h,modes[i].second.c_str());if(modes[i].first==win.options_.modeIndex)n=(int)i+1;} choose(h,n);
    }
    void updateQualityNote(){
        HWND q=ctrl(Quality);
        const int id=(int)SendMessageW(q,CB_GETITEMDATA,selected(q),0);
        setFormText(QualityNote,
              id==sr::Nis ? L"NVIDIA Image Scaling 1.0.3：方向滤波放大及锐化，非 AI；原生尺寸旁路。"
            : id==sr::Fsr1 ? L"AMD FSR 1.0：空间超分（EASU + RCAS），仅放大时运行；不生成中间帧。"
            : id==sr::Off ? L"超分已关闭；原生分辨率可在视频信息中核对。"
            : L"EdgeNet 2×：本地轻量神经网络，仅在放大时运行。");
    }
    void syncQuality(){
        HWND q=ctrl(Quality);SendMessageW(q,CB_RESETCONTENT,0,0);
        const wchar_t* names[]={L"关闭",L"EdgeNet 2× · 均衡",L"EdgeNet 2× · 质量",L"AMD FSR 1.0 · EASU + RCAS",L"",L"NVIDIA Image Scaling · NIS"};
        int want=win.options_.superResolution?win.options_.srQuality:sr::Off;
        for(int id=sr::Off;id<=sr::Nis;++id){
            if(!sr::offered(win.vendor_,id))continue;
            auto index=SendMessageW(q,CB_ADDSTRING,0,(LPARAM)names[id]);if(index<0)continue;
            SendMessageW(q,CB_SETITEMDATA,index,id);
            if(id==want)choose(q,(int)index);
        }
        updateQualityNote();
    }
    void syncForm(){
        if(!win.settings_)return;
        sync=true;
        const auto& o=win.options_;
        fillList(ctrl(Dev),win.devices_,o.deviceId,L"自动选择视频设备");syncModes();
        setText(ctrl(Profile),o.profile);setToggle(Osd,o.showOsd);setToggle(Info,o.persistentInfo);setToggle(EdgeAA,o.edgeAA);
        syncQuality();choose(ctrl(FgBackend),o.rife?1:0);
        choose(ctrl(Target),!o.frameGeneration?0:o.targetFps==60?1:o.targetFps==144?3:o.targetFps==240?4:2);
        setToggle(AutoCrop,o.autoCrop);setToggle(Raw,o.original);setToggle(Pixel,o.integerScale);setToggle(Cover,o.cover);
        setText(ctrl(Left),std::to_wstring(o.cropLeft));setText(ctrl(Top),std::to_wstring(o.cropTop));
        setText(ctrl(Right),std::to_wstring(o.cropRight));setText(ctrl(Bottom),std::to_wstring(o.cropBottom));
        setText(ctrl(Brightness),number(o.brightness,2));setText(ctrl(Contrast),number(o.contrast,2));setText(ctrl(Gamma),number(o.gamma,2));
        fillList(ctrl(Input),inputs,o.inputId,L"自动匹配采集卡（未匹配则静音）");fillList(ctrl(Output),outputs,o.outputId,L"系统默认播放设备");
        setToggle(Exclusive,o.exclusiveAudio);setToggle(Level,o.leveling);setToggle(Night,o.nightMode);
        setText(ctrl(Volume),std::to_wstring((int)std::lround(100*o.volume)));setText(ctrl(Delay),std::to_wstring(o.audioDelayMs));
        setFormText(AudioState,win.status_.audioMessage);
        sync=false;
    }
    void selectDevice(bool changedDevice){
        win.options_.deviceId=selectedId(ctrl(Dev),win.devices_);
        std::wstring profile=getText(ctrl(Profile));
        win.options_.profile=changedDevice||profile.empty()?L"默认":profile;
        win.options_.modeIndex=-1;win.notify(Action::SelectDevice);
    }
    bool readNumber(int id,double minimum,double maximum,double& value,bool integer){
        auto str=getText(ctrl(id));wchar_t* end=nullptr;
        value=std::wcstod(str.c_str(),&end);
        bool parsed=end!=str.c_str();
        while(*end&&std::iswspace(*end))++end;
        if(parsed&&!*end&&std::isfinite(value)&&value>=minimum&&value<=maximum&&(!integer||value==std::trunc(value)))return true;
        switchPage(id==Volume||id==Delay?3:2);SetFocus(ctrl(id));SendMessageW(ctrl(id),EM_SETSEL,0,-1);
        auto msg=L"请输入有效数值，范围 "+number(minimum,integer?0:2)+L" 至 "+number(maximum,integer?0:2)+L"。";
        MessageBoxW(win.settings_,msg.c_str(),L"参数无效",MB_OK|MB_ICONINFORMATION);return false;
    }
    bool applyForm(){
        Options next=win.options_;
        auto profile=getText(ctrl(Profile));if(profile.empty())profile=L"默认";
        if(profile!=next.profile){
            switchPage(0);MessageBoxW(win.settings_,L"请先点击“切换 / 新建档”，再编辑此档的设置。",L"配置档",MB_OK);return false;
        }
        int mode=selected(ctrl(Mode))-1;next.modeIndex=mode>=0&&(size_t)mode<modes.size()?modes[mode].first:-1;
        next.showOsd=toggled(Osd);next.persistentInfo=toggled(Info);next.edgeAA=toggled(EdgeAA);
        int q=(int)SendMessageW(ctrl(Quality),CB_GETITEMDATA,selected(ctrl(Quality)),0),t=selected(ctrl(Target));int targets[]={0,60,120,144,240};
        next.superResolution=q>0 && sr::offered(win.vendor_,q);if(next.superResolution)next.srQuality=q;
        next.rife=selected(ctrl(FgBackend))==1;
        next.frameGeneration=t>0;if(t>0&&t<5)next.targetFps=targets[t];
        next.autoCrop=toggled(AutoCrop);next.original=toggled(Raw);next.integerScale=toggled(Pixel);next.cover=toggled(Cover);
        double val;
        int* edges[]={&next.cropLeft,&next.cropTop,&next.cropRight,&next.cropBottom};
        for(int i=0;i<4;++i){if(!readNumber(Left+i,-8192,8192,val,true))return false;*edges[i]=(int)val;}
        if(!readNumber(Brightness,-.5,.5,val,false))return false;
        next.brightness=(float)val;
        if(!readNumber(Contrast,.5,2,val,false))return false;
        next.contrast=(float)val;
        if(!readNumber(Gamma,.5,2,val,false))return false;
        next.gamma=(float)val;
        next.inputId=selectedId(ctrl(Input),inputs);next.outputId=selectedId(ctrl(Output),outputs);
        next.exclusiveAudio=toggled(Exclusive);next.leveling=toggled(Level);next.nightMode=toggled(Night);
        if(!readNumber(Volume,0,100,val,true))return false;
        next.volume=(float)(val/100);
        if(!readNumber(Delay,-500,500,val,true))return false;
        next.audioDelayMs=(int)val;win.setOptions(next);win.notify(Action::ApplyOptions);
        // Applying with interpolation on is also an explicit request to leave
        // an overload pause, even when no FG setting itself changed.
        if(next.frameGeneration&&win.status_.flowOverloaded)win.notify(Action::RetryFrameGeneration);
        return true;
    }
    // Hit-test in screen pixels, including the dock's visible portion outside
    // the player. A hidden dock may only be awakened from *inside* the player.
    // The one-pixel side border and the resize handles are not reveal zones.
    bool insidePlayer(POINT p)const {
        HWND h=WindowFromPoint(p);
        return h && (h==win.root_||IsChild(win.root_,h)||h==win.menu_||h==tooltip);
    }
    bool hotAt(POINT p)const {
        if(!win.menu_||!insidePlayer(p))return false;
        // A hidden dock is positioned over the lower edge to make it easy to
        // reveal, but that rectangle must never steal a native resize handle.
        // Once the chrome is visible its own hit-test remains authoritative.
        if(!win.menuVisible_ && edgeAt(p)!=HTCLIENT)return false;
        RECT dock{};GetWindowRect(win.menu_,&dock);
        if(PtInRect(&dock,p)){
            POINT q=p;ScreenToClient(win.menu_,&q);
            const int r=(dock.bottom-dock.top)/2;
            const int cx=std::clamp(int(q.x),r,std::max(r,int(dock.right-dock.left)-r));
            if((q.x-cx)*(q.x-cx)+(q.y-r)*(q.y-r)<=r*r)return true;
        }
        if(edgeAt(p)!=HTCLIENT)return false;
        RECT player{};GetWindowRect(win.root_,&player);
        return PtInRect(&player,p)&&p.y<player.top+px(titleHeight);
    }
    void observe(POINT p,bool mayReveal) {
        if(movingOrSizing||IsIconic(win.root_))return;
        if(!insidePlayer(p)){
            overControls=false;win.showMenu(false);return;
        }
        bool hot=hotAt(p);
        if(hot&&mayReveal)win.showMenu(true);
        if(overControls&&!hot)leftControls=GetTickCount64();
        overControls=hot;
    }
    void pointerMove(HWND h,LPARAM lp,bool nc=false) {
        TRACKMOUSEEVENT t{sizeof(t),DWORD(TME_LEAVE|(nc?TME_NONCLIENT:0)),h,0};TrackMouseEvent(&t);
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};if(!nc)ClientToScreen(h,&p);
        // Only actual movement can reveal controls. Window re-layout can send
        // a synthetic WM_MOUSEMOVE to the newly uncovered video surface.
        bool moved=p.x!=lastMouse.x||p.y!=lastMouse.y;lastMouse=p;observe(p,moved);
    }
    void checkLeave(){
        POINT p{};if(GetCursorPos(&p))observe(p,false);
    }
    void beginMoveSize(){
        movingOrSizing=true;overControls=false;win.showMenu(false);
        if(toast)ShowWindow(toast,SW_HIDE);
        updateVisibility();
    }
    void endMoveSize(){
        movingOrSizing=false;GetCursorPos(&lastMouse);updateVisibility();
        if(expireToast>GetTickCount64())ShowWindow(toast,SW_SHOWNOACTIVATE);
    }
    void animateDock(){
        if(!fadeStart||!win.menuVisible_)return;
        float t=std::min(1.f,float(GetTickCount64()-fadeStart)/128.f);
        float eased=1.f-(1.f-t)*(1.f-t);
        SetLayeredWindowAttributes(win.menu_,0,BYTE(60+195*eased),LWA_ALPHA);
        if(t>=1.f){fadeStart=0;KillTimer(win.root_,2);}
    }
    void command(int id,int event){
        auto& o=win.options_;
        if(id>=Dev && id<TabDev && win.settings_){
            // Field focus ring around borderless edits.
            if(event==EN_SETFOCUS||event==EN_KILLFOCUS){
                for(const auto& b:formBoxes)if(b.id==id){
                    focusedField=event==EN_SETFOCUS?id:(focusedField==id?0:focusedField);
                    RECT r=fr(b.x-2,b.y-2,b.w+4,b.h+4);InvalidateRect(win.settings_,&r,FALSE);
                }
                return;
            }
            if(event==CBN_SELCHANGE||event==CBN_CLOSEUP||event==CBN_DROPDOWN)
                if(HWND c=ctrl(id))InvalidateRect(c,nullptr,FALSE);
        }
        // A fast second click on an owner-drawn button arrives as BN_DOUBLECLICKED.
        if(isToggle(id)){if(win.settings_&&(event==BN_CLICKED||event==BN_DOUBLECLICKED))setToggle(id,!toggles[id]);return;}
        if(id!=Dev && id!=Quality && event!=BN_CLICKED)return;
        switch(id){
        case Shot:win.notify(Action::Snapshot);break;
        case Record:win.notify(Action::ToggleRecord);break;
        case Sr:o.superResolution=!o.superResolution;win.notify(Action::ToggleSuperResolution);break;
        case Flow:
            // While paused by overload, the button reads "重试": one click
            // resumes. It must not silently become "off".
            if(o.frameGeneration&&win.status_.flowOverloaded){
                win.notify(Action::RetryFrameGeneration);win.presentMessage(L"正在重新开启补帧…");
            }else {o.frameGeneration=!o.frameGeneration;win.notify(Action::ToggleFrameGeneration);}
            break;
        case Mute:o.mute=!o.mute;win.notify(Action::ToggleMute);break;
        case VolDown:case VolUp:o.volume=std::clamp(o.volume+(id==VolUp?.05f:-.05f),0.f,1.f);win.notify(Action::ApplyOptions);break;
        case Original:o.original=!o.original;win.notify(Action::ApplyOptions);win.presentMessage(o.original?L"原始画面 · 已绕过裁切":L"已恢复配置档裁切");break;
        case Full:win.setFullscreen(!win.fullscreen_);win.notify(Action::ToggleFullscreen);break;
        case Settings:win.openSettings();break;
        case Dev:if(!sync&&event==CBN_SELCHANGE)selectDevice(true);break;
        case SwitchProfile:selectDevice(false);break;
        case Rescan:win.notify(Action::Refresh);break;
        case Folder:win.notify(Action::ChooseFolder);break;
        case Quality:if(!sync&&event==CBN_SELCHANGE)updateQualityNote();break;
        case Apply:if(!applyForm())return;
            [[fallthrough]];
        case Cancel:ShowWindow(win.settings_,SW_HIDE);SetFocus(win.root_);break;
        case TabDev:case TabVideo:case TabPicture:case TabAudio:switchPage(id-TabDev);break;
        default:return;
        }
        checkLeave();
        if(win.menu_)InvalidateRect(win.menu_,nullptr,FALSE);
    }
    void updateToast(const std::wstring& t) {
        if(!toast || !win.root_)return;
        toastMessage=t;expireToast=GetTickCount64()+3800;
        SetWindowPos(toast,HWND_TOP,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|
                     (movingOrSizing?SWP_HIDEWINDOW:SWP_SHOWWINDOW));
        InvalidateRect(toast,nullptr,FALSE);
    }
    void setupTips(){
        INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES};InitCommonControlsEx(&cc);
        tooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,L"",WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,
            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,win.root_,nullptr,win.instance_,nullptr);
        if(!tooltip)return;
        SendMessageW(tooltip,TTM_SETMAXTIPWIDTH,0,240);
        static const wchar_t* tips[]={L"将当前画面保存为 PNG（不含 OSD）",L"录制原始游玩片段（再次点击停止）",
            L"开关配置档选定的超分算法（仅放大时生效）",L"开关补帧；过载暂停时点击重试",L"静音/取消静音",L"减小音量",
            L"增大音量",L"全屏游玩（F11）",L"视频、裁切、音频与同步设置（F2）"};
        for(size_t k=0;k<std::size(dockIds);++k){
            TOOLINFOW ti{}; ti.cbSize=sizeof(ti);ti.uFlags=TTF_SUBCLASS;
            ti.hwnd=win.menu_;ti.uId=dockIds[k];ti.rect=hit[k];ti.lpszText=const_cast<wchar_t*>(tips[k]);
            SendMessageW(tooltip,TTM_ADDTOOLW,0,(LPARAM)&ti);
        }
    }
};

Window::Window():impl_(new Impl(*this)){}
Window::~Window(){destroy();delete impl_;}
void Window::setCallback(Callback cb){callback_=std::move(cb);}
void Window::notify(Action a){if(callback_)callback_(a,options_);}

bool Window::create(HINSTANCE h,const std::wstring& title){
    instance_=h?h:GetModuleHandleW(nullptr);
    auto reg=[&](const wchar_t* cls,WNDPROC proc,HBRUSH brush){
        WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=proc;wc.hInstance=instance_;wc.lpszClassName=cls;
        if(proc==rootProc){
            wc.hIcon=LoadIconW(instance_,MAKEINTRESOURCEW(101));
            wc.hIconSm=(HICON)LoadImageW(instance_,MAKEINTRESOURCEW(101),IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
        }
        wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.hbrBackground=brush;wc.style=CS_DBLCLKS;
        if(cls==dockClass)wc.style|=CS_DROPSHADOW;
        return RegisterClassExW(&wc)||GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
    };
    if(!reg(rootClass,rootProc,(HBRUSH)GetStockObject(BLACK_BRUSH)) ||
       !reg(panelClass,panelProc,nullptr)||!reg(dockClass,panelProc,nullptr)||
       !reg(videoClass,videoProc,(HBRUSH)GetStockObject(BLACK_BRUSH)))return false;
    // Keep native system size/move/min/max commands, but remove the entire
    // non-client area in WM_NCCALCSIZE. Chrome visibility never changes style.
    const DWORD style=WS_POPUP|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_SYSMENU|WS_CLIPCHILDREN;
    POINT mouse{};GetCursorPos(&mouse);
    MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromPoint(mouse,MONITOR_DEFAULTTOPRIMARY),&mi);
    RECT work=mi.rcWork;int w=std::min(960L,work.right-work.left),ht=std::min(540L,work.bottom-work.top);
    root_=CreateWindowExW(WS_EX_APPWINDOW,rootClass,title.c_str(),style,
                          (work.left+work.right-w)/2,(work.top+work.bottom-ht)/2,w,ht,nullptr,nullptr,instance_,this);
    if(!root_)return false;
    disableSystemOutline(root_);impl_->initFonts(windowDpi(root_));
    auto pane=[&](const wchar_t* cls,const wchar_t* name){
        return CreateWindowExW(WS_EX_NOACTIVATE,cls,name,WS_CHILD|WS_CLIPSIBLINGS,0,0,10,10,root_,nullptr,instance_,this);
    };
    video_=pane(videoClass,L"视频");osd_=pane(panelClass,L"播放状态");impl_->empty=pane(panelClass,L"等待信号");
    impl_->toast=pane(panelClass,L"操作提示");title_=pane(panelClass,L"标题栏");
    // A child cannot extend past its parent's clip rectangle. A non-activating
    // owned popup can, without adding a single row to the video/swap chain.
    menu_=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,dockClass,L"悬浮功能栏",WS_POPUP,
        0,0,10,10,root_,nullptr,instance_,this);
    if(!video_||!menu_||!osd_||!title_||!impl_->empty||!impl_->toast){destroy();return false;}
    BOOL animate=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0);impl_->animations=animate!=FALSE;
    SetLayeredWindowAttributes(menu_,0,255,LWA_ALPHA);impl_->setupTips();
    ShowWindow(video_,SW_SHOWNA);layout();impl_->updateVisibility();
    ShowWindow(root_,SW_SHOW);UpdateWindow(root_);
    if(GetCursorPos(&impl_->lastMouse))impl_->observe(impl_->lastMouse,true);
    SetTimer(root_,1,500,nullptr);return true;
}
void Window::layout(){
    if(!root_||!menu_)return;
    RECT c{};GetClientRect(root_,&c);
    int w=c.right,h=c.bottom;
    if(!w||!h)return;
    const auto px=[&](int a){return impl_->px(a);};
    SetWindowPos(video_,HWND_BOTTOM,0,0,w,h,SWP_NOACTIVATE);
    int ow=std::max(1,std::min(w-px(24),px(480))), oh=px(136);
    SetWindowPos(osd_,HWND_TOP,px(12),px(titleHeight+8),ow,oh,SWP_NOACTIVATE);
    roundRegion(osd_,ow,oh,px(13));
    int ew=std::max(1,std::min(w-px(18),px(470))), eh=std::min(h,px(184));
    SetWindowPos(impl_->empty,HWND_TOP,(w-ew)/2,std::max(0,(h-eh)/2-px(14)),ew,eh,SWP_NOACTIVATE);
    roundRegion(impl_->empty,ew,eh,px(18));
    SetWindowPos(title_,HWND_TOP,0,0,w,h,SWP_NOACTIVATE);
    impl_->shapeShell(w,h);positionDock();
    int tw=std::max(1,std::min(w-px(18),px(580))), th=px(50);
    SetWindowPos(impl_->toast,HWND_TOP,(w-tw)/2,std::max(0,h-px(85)-th),tw,th,SWP_NOACTIVATE);
    roundRegion(impl_->toast,tw,th,px(13));
}
void Window::positionDock(){
    if(!menu_||IsIconic(root_))return;
    RECT v{};GetWindowRect(video_,&v);
    int w=v.right-v.left,h=v.bottom-v.top;if(w<=0||h<=0)return;
    auto px=[&](int a){return impl_->px(a);};
    int dw=px(30);for(int x:dockWidths)dw+=px(x);
    dw=std::min(std::max(w-px(12),1),dw);const int dh=std::min(px(57),h);
    // In a normal window the pill's axis sits 8 DIP above the video edge.
    // At a work-area/full-screen boundary pull it inward to keep it clickable.
    int x=v.left+(w-dw)/2,y=v.bottom-px(8)-dh/2;
    MONITORINFO mi{sizeof(mi)};
    if(GetMonitorInfoW(MonitorFromWindow(root_,MONITOR_DEFAULTTONEAREST),&mi)){
        auto r=fullscreen_?mi.rcMonitor:mi.rcWork;const int g=px(5);
        x=std::clamp(x,int(r.left),std::max<int>(r.left,r.right-dw));
        y=std::clamp(y,int(r.top),std::max<int>(r.top,r.bottom-dh-g));
    }
    RECT prev{};GetWindowRect(menu_,&prev);
    SetWindowPos(menu_,nullptr,x,y,dw,dh,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    if(prev.right-prev.left!=dw||prev.bottom-prev.top!=dh)impl_->layoutDock();
}
void Window::setAdapterVendor(unsigned vendor){
    vendor_=vendor;setOptions(options_);
}
void Window::setOptions(const Options&o){
    options_=o;
    // A profile can survive moving the disk to a different computer. Never
    // substitute a different enhancement silently after a GPU change.
    if(options_.srQuality==sr::Off||!sr::offered(vendor_,options_.srQuality)){
        options_.superResolution=false;
        options_.srQuality=sr::fsrOnly(vendor_)?sr::Fsr1:sr::EdgeBalanced;
    }
    if(!menu_)return;
    if(settings_)impl_->syncForm();
    InvalidateRect(menu_,nullptr,FALSE);impl_->updateVisibility();
}
void Window::setStatus(const Status&s){
    bool audioChange=s.audioMessage!=status_.audioMessage;
    bool changedState=s.live!=status_.live || s.message!=status_.message;
    bool changedDock=s.recording!=status_.recording || s.flowActive!=status_.flowActive || s.flowOverloaded!=status_.flowOverloaded || s.srActive!=status_.srActive;
    status_=s;
    if(!menu_)return;
    if(changedState){impl_->updateVisibility();InvalidateRect(impl_->empty,nullptr,FALSE);}
    if(changedDock)InvalidateRect(menu_,nullptr,FALSE);
    if(IsWindowVisible(osd_))InvalidateRect(osd_,nullptr,FALSE);
    if(audioChange&&settings_)impl_->setFormText(AudioState,s.audioMessage);
}
void Window::setDevices(const Devices& d){
    devices_=d;if(settings_)fillList(impl_->ctrl(Dev),d,options_.deviceId,L"自动选择视频设备");
}
void Window::setModes(const std::vector<std::pair<int,std::wstring>>& m){
    impl_->modes=m;if(settings_)impl_->syncModes();
}
void Window::setAudioEndpoints(const Devices& i,const Devices& o){
    impl_->inputs=i;impl_->outputs=o;
    if(!settings_)return;
    fillList(impl_->ctrl(Input),i,options_.inputId,L"自动匹配采集卡（未匹配则静音）");
    fillList(impl_->ctrl(Output),o,options_.outputId,L"系统默认播放设备");
}
void Window::setAspect(double a){
    // A detected crop / changed source is a renderer concern, never a request
    // to resize the physical window. Only a user-initiated WM_SIZING reads this.
    aspect_=std::isfinite(a)&&a>=.1&&a<=10?a:0;
}
void Window::presentMessage(const std::wstring&t){impl_->updateToast(t);}
void Window::showMenu(bool show){
    if(!menu_||menuVisible_==show)return;
    menuVisible_=show;
    KillTimer(root_,2);impl_->fadeStart=0;
    if(show&&impl_->animations){
        impl_->fadeStart=GetTickCount64();
        SetLayeredWindowAttributes(menu_,0,60,LWA_ALPHA);SetTimer(root_,2,16,nullptr);
    }
    ShowWindow(menu_,show?SW_SHOWNOACTIVATE:SW_HIDE);
    ShowWindow(title_,show?SW_SHOWNOACTIVATE:SW_HIDE);
    if(!show){
        impl_->hover=impl_->captionHover=impl_->dockPressed=-1;
        if(impl_->tooltip)SendMessageW(impl_->tooltip,TTM_POP,0,0);
    }
    impl_->updateVisibility();
}
void Window::openSettings(){
    if(!settings_)impl_->createSettings();
    if(!settings_)return;
    impl_->syncForm();ShowWindow(settings_,SW_SHOW);SetForegroundWindow(settings_);SetFocus(impl_->ctrl(TabDev+impl_->page));
    notify(Action::OpenSettings);
}
void Window::setFullscreen(bool e){
    if(!root_||e==fullscreen_)return;
    fullscreen_=e;
    if(e){
        GetWindowPlacement(root_,&restorePlacement_);
        MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(root_,MONITOR_DEFAULTTONEAREST),&mi);
        if(IsZoomed(root_))ShowWindow(root_,SW_RESTORE);
        auto& r=mi.rcMonitor;SetWindowPos(root_,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);
    } else {
        SetWindowPlacement(root_,&restorePlacement_);
    }
    layout();InvalidateRect(title_,nullptr,FALSE);
}
void Window::destroy(){
    if(!root_)return;
    KillTimer(root_,1);KillTimer(root_,2);DestroyWindow(root_);
}
int Window::run(){
    MSG m{};int rc;
    while((rc=GetMessageW(&m,nullptr,0,0))>0){
        if(settings_&&IsWindowVisible(settings_)&&(m.hwnd==settings_||IsChild(settings_,m.hwnd))){
            if(m.message==WM_KEYDOWN && m.wParam==VK_ESCAPE){impl_->command(Cancel,0);continue;}
            if(IsDialogMessageW(settings_,&m))continue;
        }
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    return rc<0?1:(int)m.wParam;
}

LRESULT CALLBACK Window::rootProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){
        self=(Window*)((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)self);self->root_=h;
    }
    if(!self)return DefWindowProcW(h,msg,wp,lp);
    auto& i=*self->impl_;
    switch(msg){
    case WM_NCCALCSIZE:return 0;
    case WM_NCPAINT:return 0;
    case WM_NCACTIVATE:return TRUE;
    case WM_NCHITTEST:{
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};int edge=i.edgeAt(p);
        if(edge!=HTCLIENT)return edge;
        ScreenToClient(h,&p);
        if(self->fullscreen_||(self->menuVisible_&&i.captionAt(p)>=0))return HTCLIENT;
        // Let Windows do the entire native drag, including the drag threshold,
        // capture, cross-monitor DPI changes and snap. Never move the D3D child.
        return HTCAPTION;
    }
    case WM_NCLBUTTONDBLCLK:if(wp==HTCAPTION){i.command(Full,0);return 0;}break;
    case WM_ENTERSIZEMOVE:i.beginMoveSize();return 0;
    case WM_EXITSIZEMOVE:i.endMoveSize();return 0;
    case WM_SIZE:if(wp==SIZE_MINIMIZED)self->showMenu(false);else self->layout();break;
    case WM_MOVE:self->positionDock();break;
    case WM_DPICHANGED:{
        i.initFonts(HIWORD(wp));RECT r=*(RECT*)lp;
        if(self->fullscreen_){
            MONITORINFO mi{sizeof(mi)};
            if(GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&mi))r=mi.rcMonitor;
        }
        SetWindowPos(h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        self->layout();return 0;
    }
    case WM_NCMOUSEMOVE:i.pointerMove(h,lp,true);break;
    case WM_MOUSEMOVE:i.pointerMove(h,lp);break;
    case WM_NCMOUSELEAVE:case WM_MOUSELEAVE:i.checkLeave();break;
    case WM_TIMER:
        if(wp==2){i.animateDock();return 0;}
        if(wp!=1)break;
        {
            ULONGLONG now=GetTickCount64();
            if(self->menuVisible_){
                i.checkLeave();
                if(!i.overControls&&GetCapture()!=self->menu_&&GetCapture()!=self->title_&&now>=i.leftControls&&now-i.leftControls>=idleMs)
                    self->showMenu(false);
            }
            if(i.expireToast && now>=i.expireToast){ShowWindow(i.toast,SW_HIDE);i.expireToast=0;}
            self->notify(Action::Tick);
        }
        return 0;
    case WM_SIZING:
        if(self->aspect_>0 && !self->fullscreen_){
            // Constrain the video client area, not the outer rectangle with the caption/frame.
            RECT outer{},inside{};GetWindowRect(h,&outer);GetClientRect(h,&inside);
            int ncW=outer.right-outer.left-inside.right, ncH=outer.bottom-outer.top-inside.bottom;
            RECT* r=(RECT*)lp;int cw=std::max(1,(int)(r->right-r->left)-ncW),ch=std::max(1,(int)(r->bottom-r->top)-ncH);
            int wantedW=(int)std::lround(ch*self->aspect_),wantedH=(int)std::lround(cw/self->aspect_);
            bool horizontal=wp==WMSZ_LEFT||wp==WMSZ_RIGHT;
            bool vertical=wp==WMSZ_TOP||wp==WMSZ_BOTTOM;
            if(horizontal||(!vertical&&std::abs(wantedH-ch)<std::abs(wantedW-cw))) ch=wantedH;else cw=wantedW;
            if(wp==WMSZ_LEFT||wp==WMSZ_TOPLEFT||wp==WMSZ_BOTTOMLEFT)r->left=r->right-cw-ncW;else r->right=r->left+cw+ncW;
            if(wp==WMSZ_TOP||wp==WMSZ_TOPLEFT||wp==WMSZ_TOPRIGHT)r->top=r->bottom-ch-ncH;else r->bottom=r->top+ch+ncH;
            return TRUE;
        }break;
    case WM_GETMINMAXINFO:{
        auto p=(MINMAXINFO*)lp;p->ptMinTrackSize={i.px(395),i.px(185)};
        MONITORINFO mi{sizeof(mi)};
        if(GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi)){
            p->ptMaxPosition={mi.rcWork.left-mi.rcMonitor.left,mi.rcWork.top-mi.rcMonitor.top};
            p->ptMaxSize={mi.rcWork.right-mi.rcWork.left,mi.rcWork.bottom-mi.rcWork.top};
        }
        return 0;
    }
    case WM_KEYDOWN:
        if(!(lp&(1L<<30))){
            int id=wp==VK_F11?Full:wp==VK_F2?Settings:wp=='M'?Mute:wp=='O'?Original:wp=='P'?Shot:wp=='R'?Record:0;
            if(wp==VK_ESCAPE&&self->fullscreen_)id=Full;
            if(id){i.command(id,0);return 0;}
        }
        break;
    case WM_CLOSE:self->notify(Action::Close);if(IsWindow(h))DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    case WM_NCDESTROY:self->root_=self->video_=self->menu_=self->osd_=self->title_=self->settings_=nullptr;break;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
LRESULT CALLBACK Window::panelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){self=(Window*)((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)self);}
    if(!self)return DefWindowProcW(h,msg,wp,lp);
    auto& i=*self->impl_;
    switch(msg){
    case WM_DPICHANGED:if(h==self->settings_){i.fitSettings(HIWORD(wp),*(RECT*)lp,false);return 0;}break;
    case WM_EXITSIZEMOVE:if(h==self->settings_){RECT r{};GetWindowRect(h,&r);i.fitSettings(windowDpi(h),r,false);}break;
    case WM_MOUSEACTIVATE:if(h==self->menu_)return MA_NOACTIVATE;break;
    case WM_NCHITTEST:
        if(h==self->osd_||h==i.empty||h==i.toast)return HTTRANSPARENT;
        if(h==self->title_){
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(i.edgeAt(p)!=HTCLIENT)return HTTRANSPARENT;
            ScreenToClient(h,&p);return i.captionAt(p)>=0?HTCLIENT:HTTRANSPARENT;
        }break;
    case WM_PAINT:i.paint(h);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_DRAWITEM:if(h==self->settings_&&lp&&i.drawButton(*(DRAWITEMSTRUCT*)lp))return TRUE;break;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:
        if(h==self->settings_){SetBkColor((HDC)wp,sBg);SetTextColor((HDC)wp,sText);return (LRESULT)i.bgBrush;}break;
    case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:
        // Edits sit inside painted fields; the combo drop-down list matches.
        if(h==self->settings_){SetBkColor((HDC)wp,sField);SetTextColor((HDC)wp,sText);return (LRESULT)i.fieldBrush;}break;
    case WM_COMMAND:
        if(h==self->settings_){if(LOWORD(wp)==IDCANCEL)i.command(Cancel,0);else if(LOWORD(wp)==IDOK)i.command(Apply,0);else i.command(LOWORD(wp),HIWORD(wp));return 0;}break;
    case WM_CLOSE:if(h==self->settings_){i.command(Cancel,0);return 0;}break;
    case WM_MOUSEMOVE:
        if(h!=self->settings_)i.pointerMove(h,lp);
        if(h==self->menu_){
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};int index=i.indexAt(p);
            if(i.hover!=index){i.hover=index;InvalidateRect(h,nullptr,FALSE);}
        }else if(h==self->title_){
            int k=i.captionAt({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if(k!=i.captionHover){i.captionHover=k;InvalidateRect(h,nullptr,FALSE);}
        }break;
    case WM_MOUSELEAVE:
        if(h==self->menu_||h==self->title_){i.hover=i.captionHover=-1;InvalidateRect(h,nullptr,FALSE);}
        if(h!=self->settings_)i.checkLeave();
        break;
    case WM_LBUTTONDOWN:
        if(h==self->title_){
            i.captionPressed=i.captionAt({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if(i.captionPressed>=0)SetCapture(h);
            return 0;
        }
        if(h==self->menu_){
            i.dockPressed=i.indexAt({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if(i.dockPressed>=0){SetCapture(h);InvalidateRect(h,nullptr,FALSE);}return 0;
        }break;
    case WM_CAPTURECHANGED:
        if(h==self->title_)i.captionPressed=-1;
        if(h==self->menu_){i.dockPressed=-1;InvalidateRect(h,nullptr,FALSE);}break;
    case WM_LBUTTONUP:
        if(h==self->title_){
            int k=i.captionPressed;i.captionPressed=-1;
            if(GetCapture()==h)ReleaseCapture();
            if(k>=0&&k==i.captionAt({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})){
                if(k==0)ShowWindow(self->root_,SW_MINIMIZE);
                else if(k==2)PostMessageW(self->root_,WM_CLOSE,0,0);
                else if(self->fullscreen_)i.command(Full,0);
                else ShowWindow(self->root_,IsZoomed(self->root_)?SW_RESTORE:SW_MAXIMIZE);
            }
            return 0;
        }
        if(h==self->menu_){
            int index=i.indexAt({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}),pressed=i.dockPressed;
            if(GetCapture()==h)ReleaseCapture();
            if(index>=0&&index==pressed)i.command(dockIds[index],0);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
LRESULT CALLBACK Window::videoProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){self=(Window*)((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)self);}
    if(self){
        if(msg==WM_NCHITTEST){
            // Let the root return the real edge or caption code; video is a
            // child HWND, so returning HTCAPTION here would move the surface!
            if(SendMessageW(self->root_,WM_NCHITTEST,wp,lp)!=HTCLIENT)return HTTRANSPARENT;
        }
        if(msg==WM_MOUSEMOVE){self->impl_->pointerMove(h,lp);return 0;}
        if(msg==WM_MOUSELEAVE){self->impl_->checkLeave();return 0;}
        if(msg==WM_LBUTTONDBLCLK){self->impl_->command(Full,0);return 0;}
        if(msg==WM_LBUTTONDOWN){SetFocus(self->root_);return 0;}
    }
    return DefWindowProcW(h,msg,wp,lp);
}
} // namespace capui

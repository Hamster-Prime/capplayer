#include "ui.h"
#include "capabilities.h"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <iterator>
#include <map>
#include <optional>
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
constexpr int formW=860, formH=640, sideW=200, cardX=224, cardW=612, innerX=240, innerW=580, fieldX=388, footerY=584;
constexpr int pageCount=7;
enum Id { Shot=101, Record, Sr, Flow, Mute, VolDown, VolUp, Full, Settings, Source, Resolution, FrameRate, Noise,
    Dev=201, CapRes, CapRate, CapPixel, CapAudio, CapSpace, CapRange, CapNote, Profile, SwitchProfile, Rescan, Folder,
    Denoise, DnLuma, DnChroma, Nr, NrRuntimeBox, NrIntensity, NrNote, Aa, AaMethod, AaQuality, AaMlaaThreshold, AaMlaaStrength, AaTemporal,
    SrOn, SrAlgo, SrTarget, DlssModel, FsrSharp, SmartSr, SrNote, VideoHdr, HdrNote, DualSr, DualQuality, DualTarget,
    FgBackend, FgMult, VfgQuality, FgNote, FlowBackend, ContentBox, FgAdaptive, Pacing, MotionRefine, HudLock, DlssgLite, VfgAuto, FgStrict,
    ColorOn, ColExposure, ColContrast, ColHighlights, ColShadows, ColWhites, ColBlacks, ColTemperature, ColTint, ColVibrance,
    ColSaturation, ColTexture, ColClarity, ColDehaze, FlipVertical,
    AudioOut, Volume, MuteToggle, Stereo, AudioSyncBox, AudioOffset, Ingress, AudioState,
    DisplaySyncBox, OutRate, OutFps, LowQueue, Vrr, HdrOut, ForceSdr, Osd, Info,
    Apply, Cancel, XessFlow,
    TabDev=401 };
const Id dockIds[]={Source,Resolution,FrameRate,Sr,Flow,Noise,Shot,Record,Mute,VolDown,VolUp,Full,Settings};
const wchar_t* dockTitles[]={L"设备",L"分辨率",L"帧率",L"超分",L"补帧",L"AI 降噪",L"截图",L"录制",L"声音",L"−",L"＋",L"全屏",L"设置"};
const int dockWidths[]={68,82,68,64,64,76,56,56,70,38,38,56,56};
const Id toggleIds[]={Denoise,Nr,Aa,SrOn,SmartSr,VideoHdr,DualSr,FgAdaptive,Pacing,MotionRefine,HudLock,DlssgLite,VfgAuto,FgStrict,
    ColorOn,FlipVertical,MuteToggle,Stereo,LowQueue,Vrr,ForceSdr,Osd,Info,XessFlow};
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
// Up to `precision` decimals without trailing zeros (59.94, 12.5, 60).
std::wstring trimmed(double v,int precision=3){
    auto s=number(v,precision);
    if(s.find(L'.')!=s.npos){while(!s.empty()&&s.back()==L'0')s.pop_back();if(!s.empty()&&s.back()==L'.')s.pop_back();}
    return s==L"-0"?L"0":s;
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
    case 1: // denoise and anti-aliasing: a soft dot field
        Ellipse(dc,xx(3),yy(3),xx(11),yy(11));Ellipse(dc,xx(13),yy(5),xx(21),yy(13));Ellipse(dc,xx(7),yy(13),xx(15),yy(21));break;
    case 2: // super resolution: frame with an enlarging arrow
        Rectangle(dc,xx(2),yy(8),xx(15),yy(21));line(9,14,21,3);line(14,3,21,3);line(21,3,21,10);break;
    case 3: // frame generation: double chevron
        line(3,5,10,12);line(10,12,3,19);line(11,5,18,12);line(18,12,11,19);line(21,5,21,19);break;
    case 4: // colour: half-filled circle
        Ellipse(dc,xx(3),yy(3),xx(21),yy(21));line(12,3,12,21);break;
    case 5: // audio: speaker and wave
        line(2,9,6,9);line(6,9,12,4);line(12,4,12,20);line(12,20,6,15);line(6,15,2,15);line(2,15,2,9);
        line(16,8,19,12);line(19,12,16,16);break;
    default: // display: monitor with refresh arrows
        RoundRect(dc,xx(2),yy(3),xx(22),yy(17),MulDiv(4,size,24),MulDiv(4,size,24));line(12,17,12,21);line(7,21,17,21);
        line(8,10,16,10);line(13,7,16,10);break;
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
    Devices audioInputs,audioOutputs;
    const capplayer::Capabilities* caps=nullptr;
    const capplayer::FgRuntimeHints* hints=nullptr;
    std::vector<HWND> pages[pageCount];
    struct FormControl{HWND h;int x,y,w,height;bool strong;};
    std::vector<FormControl> formControls;
    // Painted (non-window) parts of the form, in DIP. page -1 = every page.
    struct FormText{int page,x,y,w,h;std::wstring s;TextStyle style;int id;};
    struct FormBox{int page,x,y,w,h;bool field;int id;};
    std::vector<FormText> formTexts;
    std::vector<FormBox> formBoxes;
    std::map<int,bool> toggles;
    std::optional<Options> draft;
    int focusedField=0;
    static inline WNDPROC comboBase=nullptr;
    int formDpi=96;
    std::array<RECT,std::size(dockIds)> hit{};
    int page=0, hover=-1, captionHover=-1, captionPressed=-1, dpi=96;
    bool sync=false, movingOrSizing=false, overControls=false, animations=true, floatingSettings=false;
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
        // Small players use two rows, keeping every setting easy to hit.
        const bool twoRows=c.bottom>px(70);
        auto row=[&](size_t first,size_t end,int top,int bottom){
            int total=0;for(size_t i=first;i<end;++i)total+=dockWidths[i];
            const int x=px(15),avail=int(c.right)-2*x;
            int accumulated=0;
            for(size_t i=first;i<end;++i){int start=accumulated;accumulated+=dockWidths[i];
                hit[i]={x+avail*start/total,top+px(4),x+avail*accumulated/total,bottom-px(4)};}
        };
        if(twoRows){row(0,6,0,c.bottom/2);row(6,hit.size(),c.bottom/2,c.bottom);}
        else row(0,hit.size(),0,c.bottom);
        roundRegion(win.menu_,c.right,c.bottom,twoRows?px(26):c.bottom);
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
        case Source:rect(2,3,22,17);line(12,17,12,22);line(7,22,17,22);break;
        case Noise:oval(3,3,10,10);oval(14,5,21,12);oval(8,15,15,22);break;
        case Shot:rect(2,6,23,21);line(6,6,8,3);line(8,3,15,3);line(15,3,18,6);oval(8,8,17,17);break;
        case Record:
            oval(2,2,22,22);SetDCBrushColor(dc,fg);SelectObject(dc,GetStockObject(DC_BRUSH));
            if(win.status_.recording)rect(8,8,16,16);else oval(7,7,17,17);break;
        case Sr:rect(2,4,20,21);line(7,16,21,2);line(14,2,21,2);line(21,2,21,9);break;
        case Flow:line(2,5,10,12);line(10,12,2,19);line(10,5,18,12);line(18,12,10,19);line(21,5,21,19);break;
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
        auto detail=s.algorithm.empty()?std::wstring(L"未启用画质增强"):s.algorithm;
        if(!s.warning.empty())detail=s.warning;
        const std::pair<const wchar_t*,std::wstring> rows[]={
            {L"画面",s.mode},
            {L"帧率",L"采集 "+number(s.sourceFps)+L"  ·  呈现 "+number(s.presentFps)+L" fps"+(s.fgMultiplier>1?L"  ·  补帧 "+std::to_wstring(s.fgMultiplier)+L"X":std::wstring())},
            {L"增强",detail},
            {L"延迟",L"采集帧龄约 "+number(s.videoDelayMs)+L" ms  ·  非端到端"}};
        int y=px(43);
        for(size_t k=0;k<std::size(rows);++k){
            draw(dc,smallFont,RGB(128,141,156),{px(16),y,px(58),y+px(22)},rows[k].first);
            const bool warn=k==2&&!s.warning.empty();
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
             s.message.empty()?L"连接采集卡，点击底部悬浮栏的“设备”选择视频源。":s.message,DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL);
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
            InflateRect(&inside,-px(1),-px(1));panel(dc,inside,c.bottom>px(70)?px(26):c.bottom,surface);
            for(size_t i=0;i<hit.size();++i){
                RECT r=hit[i];bool active=(dockIds[i]==Record&&s.recording)||(dockIds[i]==Sr&&s.srActive)||(dockIds[i]==Flow&&s.flowActive)||(dockIds[i]==Noise&&s.nrActive)||(dockIds[i]==Mute&&o.mute);
                const bool warn=false;
                // Separate capture, enhancement, audio and window actions
                // into quiet groups; use color *and* label/state for selection.
                if(dockIds[i]==Sr||dockIds[i]==Shot||dockIds[i]==Mute||dockIds[i]==Full){
                    const int cy=(r.top+r.bottom)/2;
                    RECT rule{r.left,cy-px(9),r.left+std::max(1,px(1)),cy+px(9)};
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
                if(dockIds[i]==Mute)label=o.mute?L"已静音":(L"音量 "+std::to_wstring((int)std::lround(o.volume*100)));
                if(dockIds[i]==Full&&win.fullscreen_)label=L"还原";
                if(dockIds[i]==Mute && r.right-r.left<px(65))label=o.mute?L"静音":std::to_wstring((int)std::lround(o.volume*100))+L"%";
                if(dockIds[i]==VolDown)label=L"减";
                if(dockIds[i]==VolUp)label=L"加";
                auto fg=warn?RGB(255,196,128):active?(dockIds[i]==Record?RGB(255,161,146):mint):RGB(236,241,246);
                if(dockIds[i]==Resolution||dockIds[i]==FrameRate){
                    const auto list=formatLists.find(o.deviceId);
                    const auto* f=o.formatKey.empty()||list==formatLists.end()?nullptr:
                        veyra::source::selectCaptureFormat(list->second.formats,-1,o.formatKey);
                    std::wstring value=L"自动";
                    if(f)value=dockIds[i]==Resolution?std::to_wstring(f->width)+L"×"+std::to_wstring(f->height):trimmed(f->fps,2);
                    else if(dockIds[i]==FrameRate&&s.sourceFps>0)value=trimmed(s.sourceFps,2);
                    RECT valueRect=r;valueRect.bottom=r.top+px(25);
                    draw(dc,smallFont,fg,valueRect,value,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
                }else drawGlyph(dc,dockIds[i],r,fg);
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
    int formX(int x)const{return x+(floatingSettings?16-cardX:0);}
    RECT fr(int x,int y,int w,int h)const{return {fp(formX(x)),fp(y),fp(formX(x+w)),fp(y+h)};}
    bool visibleOn(int p)const{return p<0||p==page;}
    void paintSettings(HDC target,RECT c){
        // Double-buffered: the form is repainted on every page switch.
        HDC dc=CreateCompatibleDC(target);HBITMAP bmp=CreateCompatibleBitmap(target,c.right,c.bottom);
        auto oldBmp=SelectObject(dc,bmp);
        fill(dc,c,sBg);
        if(!floatingSettings){
            fill(dc,{0,0,fp(sideW),c.bottom},sSide);
            fill(dc,{fp(sideW),0,fp(sideW)+std::max(1,fp(1)),c.bottom},sCardLine);
        }
        fill(dc,fr(cardX,footerY,cardW,1),sCardLine);
        for(const auto& b:formBoxes){
            if(!visibleOn(b.page)||(floatingSettings&&b.x<cardX))continue;
            RECT r=fr(b.x,b.y,b.w,b.h);
            if(b.field)panel(dc,r,fp(8),sField,focusedField==b.id?mint:sFieldLine);
            else panel(dc,r,fp(14),sCard,sCardLine);
        }
        for(const auto& t:formTexts){
            if(!visibleOn(t.page)||t.s.empty()||(floatingSettings&&t.x<cardX))continue;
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
            SendMessageW(c.h,CB_SETITEMHEIGHT,0,fp(40)); // two-line rows (choice + reason)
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
        const int width=floatingSettings?cardW+32:formW;
        int availableHeight=work.bottom-work.top-ncH;
        RECT dock{};bool below=false;
        if(floatingSettings){
            GetWindowRect(win.menu_,&dock);
            const int above=dock.top-work.top-px(10),under=work.bottom-dock.bottom-px(10);
            below=above<MulDiv(formH,physicalDpi,96)&&under>above;
            availableHeight=std::max(1,below?under:above);
        }
        int next=std::max(1,std::min({physicalDpi,int((work.right-work.left-ncW)*96/width),
                                                  availableHeight*96/formH}));
        if(next!=formDpi||!formFont){
            formDpi=next;
            HFONT old[]={formFont,formStrong,formSmall,formTitle,formHeader};
            formFont=makeFont(fp(14),false);formStrong=makeFont(fp(14),true);formSmall=makeFont(fp(13),false);
            formTitle=makeFont(fp(22),true);formHeader=makeFont(fp(15),true);
            for(auto &c:formControls){
                SendMessageW(c.h,WM_SETFONT,(WPARAM)(c.strong?formStrong:formFont),TRUE);
            }
            sizeCombos();
            for(HFONT f:old)DeleteObject(f);
            InvalidateRect(win.settings_,nullptr,FALSE);
        }
        for(auto& c:formControls){
            SetWindowPos(c.h,nullptr,fp(formX(c.x)),fp(c.y),fp(c.w),fp(c.height),SWP_NOZORDER|SWP_NOACTIVATE);
            if(c.x<cardX)ShowWindow(c.h,floatingSettings?SW_HIDE:SW_SHOWNA);
        }
        int w=fp(width)+ncW,h=fp(formH)+ncH;
        int x=center?(anchor.left+anchor.right-w)/2:anchor.left;
        int y=center?(anchor.top+anchor.bottom-h)/2:anchor.top;
        if(floatingSettings){
            x=(dock.left+dock.right-w)/2;y=below?dock.bottom+px(10):dock.top-px(10)-h;
        }
        x=std::clamp(x,int(work.left),std::max<int>(work.left,work.right-w));
        y=std::clamp(y,int(work.top),std::max<int>(work.top,work.bottom-h));
        SetWindowPos(win.settings_,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
        if(floatingSettings)roundRegion(win.settings_,w,h,fp(18));else SetWindowRgn(win.settings_,nullptr,TRUE);
        InvalidateRect(win.settings_,nullptr,FALSE);
    }
    HWND button(const wchar_t* label,int id,int x,int y,int w,int h,LONG_PTR kind){
        HWND b=CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            fp(formX(x)),fp(y),fp(w),fp(h),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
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
            fp(formX(x+10)),fp(y+5),fp(w-20),fp(20),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
        if(e)formControl(e,x+10,y+5,w-20,20,false);
        return e;
    }
    HWND combo(int id,int x,int y,int w,int dropHeight=320){
        // Owner-drawn list so unavailable backends can be greyed with their reason.
        HWND c=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,
            fp(formX(x)),fp(y),fp(w),fp(dropHeight),win.settings_,(HMENU)(INT_PTR)id,win.instance_,nullptr);
        if(!c)return c;
        // Paint the closed field ourselves so it matches the edits on every
        // Windows release; the drop-down list is drawn in WM_DRAWITEM.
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
                const bool enabled=IsWindowEnabled(h)!=FALSE;
                panel(dc,c,i.fp(8),enabled?sField:RGB(31,36,43),hot?mint:sFieldLine);
                std::wstring value;int n=(int)SendMessageW(h,CB_GETCURSEL,0,0);
                if(n>=0){
                    int len=(int)SendMessageW(h,CB_GETLBTEXTLEN,n,0);
                    if(len>0){value.resize(size_t(len)+1);SendMessageW(h,CB_GETLBTEXT,n,(LPARAM)value.data());value.resize(wcslen(value.c_str()));}
                }
                RECT t=c;t.left+=i.fp(10);t.right-=i.fp(30);
                draw(dc,i.formFont,enabled?sText:sMuted,t,value);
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
    // Drop-down rows: unavailable entries are muted and carry their reason.
    bool drawComboItem(const DRAWITEMSTRUCT& d){
        if(d.CtlType!=ODT_COMBOBOX)return false;
        RECT r=d.rcItem;HDC dc=d.hDC;
        if(d.itemState&ODS_COMBOBOXEDIT){fill(dc,r,sField);return true;} // closed field: comboProc paints it
        const bool selected=(d.itemState&ODS_SELECTED)!=0;
        fill(dc,r,selected?RGB(40,66,60):sField);
        if(d.itemID==UINT(-1))return true;
        const auto* choice=choiceAt(int(d.CtlID),int(d.itemData));
        std::wstring label=choice?choice->label:L"";
        if(!choice){int len=(int)SendMessageW(d.hwndItem,CB_GETLBTEXTLEN,d.itemID,0);
            if(len>0){label.resize(size_t(len)+1);SendMessageW(d.hwndItem,CB_GETLBTEXT,d.itemID,(LPARAM)label.data());label.resize(wcslen(label.c_str()));}}
        const bool disabled=choice&&choice->disabled;
        RECT t=r;t.left+=fp(10);t.right-=fp(8);
        COLORREF color=disabled?RGB(104,114,126):sText;
        if(choice&&!choice->note.empty()){
            RECT top=t;top.bottom=(r.top+r.bottom)/2+fp(1);RECT bottom=t;bottom.top=top.bottom-fp(2);
            draw(dc,formFont,color,top,label,DT_LEFT|DT_SINGLELINE|DT_BOTTOM);
            draw(dc,formSmall,disabled?RGB(96,106,118):sMuted,bottom,choice->note,DT_LEFT|DT_SINGLELINE|DT_TOP);
        }else draw(dc,formFont,color,t,label);
        return true;
    }
    bool measureComboItem(MEASUREITEMSTRUCT& m){
        if(m.CtlType!=ODT_COMBOBOX)return false;
        // Rows with a reason use two lines; height is uniform (CBS_OWNERDRAWFIXED).
        m.itemHeight=UINT(m.itemID==UINT(-1)?fp(30)-6:fp(40));
        return true;
    }
    bool drawButton(const DRAWITEMSTRUCT& d){
        if(d.CtlType!=ODT_BUTTON)return false;
        const int id=int(d.CtlID);
        const auto tag=GetWindowLongPtrW(d.hwndItem,GWLP_USERDATA);
        const int kind=int(tag&0xff);
        const bool pressed=(d.itemState&ODS_SELECTED)!=0,focus=(d.itemState&ODS_FOCUS)&&!(d.itemState&ODS_NOFOCUSRECT);
        const bool disabled=(d.itemState&ODS_DISABLED)!=0;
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
            if(on)pill(dc,track,disabled?RGB(62,110,96):pressed?RGB(76,196,158):mint);
            else panel(dc,track,track.bottom-track.top,pressed?RGB(48,56,66):sField,sFieldLine);
            const int k=fp(12),ky=(track.top+track.bottom-k)/2,kx=on?track.right-fp(3)-k:track.left+fp(3);
            pill(dc,{kx,ky,kx+k,ky+k},on?sAccentInk:RGB(176,186,198));
            if(focus){RECT ring=track;InflateRect(&ring,fp(3),fp(3));panel(dc,ring,ring.bottom-ring.top,CLR_INVALID,RGB(150,232,204));}
            RECT t=r;t.left=track.right+fp(12);draw(dc,formFont,disabled?sMuted:sText,t,label);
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

    // ---- choice lists (combo boxes) ----
    struct Choice { int value=0; std::wstring key, label, note; bool disabled=false; };
    std::map<int,std::vector<Choice>> choices;
    std::map<int,int> lastValid; // id -> last selected enabled index
    const Choice* choiceAt(int id,int index)const{
        auto it=choices.find(id);
        return it==choices.end()||index<0||size_t(index)>=it->second.size()?nullptr:&it->second[size_t(index)];
    }
    void setChoices(int id,std::vector<Choice> list,int value,const std::wstring& key=L""){
        HWND h=ctrl(id);if(!h)return;
        const bool wasSync=sync;sync=true;
        SendMessageW(h,CB_RESETCONTENT,0,0);
        int pick=-1;
        for(size_t k=0;k<list.size();++k){
            auto index=SendMessageW(h,CB_ADDSTRING,0,(LPARAM)list[k].label.c_str());
            if(index<0)continue;
            SendMessageW(h,CB_SETITEMDATA,index,LPARAM(k));
            const bool match=key.empty()?list[k].value==value:list[k].key==key;
            if(match&&pick<0)pick=int(index);
        }
        choices[id]=std::move(list);
        if(pick<0&&!choices[id].empty())pick=0;
        if(pick>=0)choose(h,pick);
        lastValid[id]=pick;
        sync=wasSync;
    }
    const Choice* chosen(int id)const{
        HWND h=ctrl(id);if(!h)return nullptr;
        int n=selected(h);if(n<0)return nullptr;
        return choiceAt(id,int(SendMessageW(h,CB_GETITEMDATA,n,0)));
    }
    int chosenValue(int id,int fallback=0)const{auto c=chosen(id);return c?c->value:fallback;}
    std::wstring chosenKey(int id)const{auto c=chosen(id);return c?c->key:L"";}
    // A greyed row cannot be chosen: restore the previous row and say why.
    bool acceptSelection(int id){
        auto c=chosen(id);
        if(c&&c->disabled){
            HWND h=ctrl(id);const bool wasSync=sync;sync=true;choose(h,lastValid[id]);sync=wasSync;
            win.presentMessage(c->note.empty()?L"此选项在当前电脑上不可用":c->note);
            return false;
        }
        lastValid[id]=selected(ctrl(id));
        return true;
    }
    const capplayer::Capability* cap(const std::string& id)const{return caps?&caps->get(id):nullptr;}
    Choice capChoice(int value,const std::wstring& label,const std::string& capId){
        Choice c{value,L"",label};
        if(auto k=cap(capId);k&&!k->available){c.disabled=true;c.note=k->reason;}
        return c;
    }

    void createSettings(){
        RECT owner{};GetWindowRect(win.root_,&owner);
        HWND tab=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,panelClass,L"CapPlayer · 设置",
            WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,(owner.left+owner.right)/2,(owner.top+owner.bottom)/2,100,100,win.root_,nullptr,win.instance_,&win);
        if(!tab)return;
        win.settings_=tab;darkCaption(tab);
        formTexts.clear();formBoxes.clear();formControls.clear();for(auto& p:pages)p.clear();
        fitSettings(windowDpi(tab),owner,true);
        const int fw=innerX+innerW-fieldX;      // full-width field
        const int half=(fw-14)/2, x2=fieldX+half+14;
        // Shared chrome: sidebar navigation and footer actions.
        page=-1;
        text(24,20,sideW-36,32,L"设置",TxTitle);
        text(24,54,sideW-36,20,L"CapPlayer 采集卡播放器",TxSmall);
        const wchar_t* sections[pageCount]={L"设备与采集",L"降噪与抗锯齿",L"超分辨率",L"补帧",L"色彩",L"声音",L"显示与界面"};
        for(int i=0;i<pageCount;++i)button(sections[i],TabDev+i,12,92+i*46,sideW-24,40,BtnNav);
        text(24,formH-40,sideW-36,20,L"画质与补帧引擎：Veyra",TxSmall);
        text(cardX,footerY+14,300,32,L"Esc 取消  ·  Enter 应用",TxSmall);
        button(L"取消",Cancel,cardX+cardW-196,footerY+14,88,32,BtnSecondary);
        button(L"应用并关闭",Apply,cardX+cardW-100,footerY+14,100,32,BtnPrimary);

        page=0;
        pageHeader(L"设备与采集",L"选择采集卡和输入格式；格式、音频或色彩改动会重新连接。");
        card(88,248,L"信号源");
        label(L"视频设备",innerX,132,120);combo(Dev,fieldX,132,fw);
        label(L"分辨率 / 帧率",innerX,170,120);combo(CapRes,fieldX,170,half);combo(CapRate,x2,170,half);
        label(L"像素格式",innerX,208,120);combo(CapPixel,fieldX,208,fw);
        label(L"采集音频",innerX,246,120);combo(CapAudio,fieldX,246,fw);
        label(L"传输 / 范围",innerX,284,120);combo(CapSpace,fieldX,284,half);combo(CapRange,x2,284,half);
        text(innerX,316,innerW,18,L"",TxSmall,CapNote);
        card(348,104,L"配置档");
        label(L"配置档名",innerX,392,120);edit(Profile,L"默认",fieldX,392,170);
        SendMessageW(ctrl(Profile),EM_SETLIMITTEXT,64,0);
        button(L"切换 / 新建档",SwitchProfile,fieldX+180,391,124,32,BtnSecondary|onCard);
        button(L"刷新设备",Rescan,innerX+innerW-104,391,104,32,BtnSecondary|onCard);
        text(innerX,428,innerW,20,L"同一张采集卡背后更换 HDMI 源时驱动无法区分，请手动切换档名（如 Switch、电视盒子）。",TxSmall);
        card(464,72,nullptr);
        text(innerX,476,380,24,L"截图与录制",TxHeader);
        text(innerX,500,420,20,L"保存在所选本地目录；首次保存时询问，之后按时间戳命名。",TxSmall);
        button(L"保存目录…",Folder,innerX+innerW-104,482,104,32,BtnSecondary|onCard);

        page=1;
        pageHeader(L"降噪与抗锯齿",L"降噪去除压缩与传输噪点；抗锯齿柔化画面里的阶梯边缘。");
        card(88,128,L"视频降噪");
        toggle(Denoise,L"启用视频降噪（双边均值，开销很小）",innerX,126,innerW);
        label(L"亮度 / 色度（%）",innerX,162,140);edit(DnLuma,L"20",fieldX,162,half);edit(DnChroma,L"60",x2,162,half);
        text(innerX,196,innerW,18,L"来自 Magpie / Anime4K 的双边均值降噪；色度强度可以比亮度更高。",TxSmall);
        card(228,150,L"AI 降噪（NR）");
        toggle(Nr,L"启用 AI 降噪",innerX,266,innerW);
        label(L"运行库",innerX,302,140);combo(NrRuntimeBox,fieldX,302,fw);
        label(L"强度（%）",innerX,340,140);edit(NrIntensity,L"100",fieldX,340,half);
        text(x2,340,half,30,L"",TxSmall,NrNote);
        card(390,182,L"抗锯齿");
        toggle(Aa,L"启用抗锯齿",innerX,428,innerW);
        label(L"方法 / 质量",innerX,464,140);combo(AaMethod,fieldX,464,half);combo(AaQuality,x2,464,half);
        label(L"MLAA 阈值 / 强度",innerX,502,140);edit(AaMlaaThreshold,L"0.08",fieldX,502,half);edit(AaMlaaStrength,L"1.00",x2,502,half);
        label(L"SMAA 时域",innerX,540,140);combo(AaTemporal,fieldX,540,fw);

        page=2;
        pageHeader(L"超分辨率",L"把采集画面放大到目标分辨率。RTX 视频超分专为压缩视频训练。");
        card(88,236,L"超分辨率");
        toggle(SrOn,L"启用超分辨率",innerX,126,innerW);
        label(L"算法",innerX,162,140);combo(SrAlgo,fieldX,162,fw,420);
        label(L"目标分辨率",innerX,200,140);combo(SrTarget,fieldX,200,fw);
        label(L"DLSS 模型 / FSR 锐化",innerX,238,140);combo(DlssModel,fieldX,238,half);edit(FsrSharp,L"0",x2,238,half);
        toggle(SmartSr,L"智能超分（识别主机自行放大的画面，仅 RTX 视频超分标准）",innerX,276,innerW);
        text(innerX,304,innerW,18,L"",TxSmall,SrNote);
        card(336,92,L"RTX 视频 HDR");
        toggle(VideoHdr,L"把 SDR 画面实时转为 HDR（需要 NVIDIA RTX 与 HDR 显示器）",innerX,374,innerW);
        text(innerX,402,innerW,18,L"",TxSmall,HdrNote);
        card(440,120,L"双重超分");
        toggle(DualSr,L"启用第二次超分",innerX,478,innerW);
        label(L"算法 / 目标",innerX,516,140);combo(DualQuality,fieldX,516,half,420);combo(DualTarget,x2,516,half);

        page=3;
        pageHeader(L"补帧",L"在两帧真实画面之间生成中间帧。会增加约一帧的等待与 GPU 负载。");
        card(88,184,L"补帧方式");
        label(L"补帧方式",innerX,126,140);combo(FgBackend,fieldX,126,fw,440);
        label(L"倍率 / VFG 质量",innerX,164,140);combo(FgMult,fieldX,164,half);combo(VfgQuality,x2,164,half);
        text(innerX,202,innerW,58,L"",TxNote,FgNote);
        card(284,176,L"运动与节奏");
        label(L"光流",innerX,322,140);combo(FlowBackend,fieldX,322,fw);
        label(L"内容帧率",innerX,360,140);combo(ContentBox,fieldX,360,fw);
        toggle(FgAdaptive,L"自适应倍率",innerX,398,286);toggle(Pacing,L"帧节奏修复",innerX+296,398,innerW-296);
        toggle(MotionRefine,L"边缘神盾（精修光流运动）",innerX,426,286);toggle(HudLock,L"HUD 自动锁定",innerX+296,426,innerW-296);
        card(472,96,L"厂商选项");
        toggle(DlssgLite,L"DLSS 性能模式",innerX,508,286);toggle(VfgAuto,L"VFG 自动调控",innerX+296,508,innerW-296);
        toggle(FgStrict,L"严格准入（更稳，生成帧更少）",innerX,536,286);
        toggle(XessFlow,L"XeSS 使用所选光流",innerX+296,536,innerW-296);

        page=4;
        pageHeader(L"色彩",L"Lightroom 式调色，实时生效，不重建处理链。滑块范围 −100～100，曝光 −5～5。");
        card(88,250,L"色彩调整");
        toggle(ColorOn,L"启用色彩调整",innerX,126,innerW);
        const wchar_t* colorLabels[]={L"曝光",L"对比度",L"高光",L"阴影",L"白色",L"黑色",L"色温",L"色调",L"鲜艳度",L"饱和度",L"纹理",L"清晰度",L"去朦胧"};
        for(int i=0;i<13;++i){
            const int col=i%4,row=i/4,x=innerX+col*146,y=166+row*40;
            label(colorLabels[i],x,y,54);edit(ColExposure+i,L"0",x+56,y,82);
        }
        card(350,80,L"采集画面方向");
        toggle(FlipVertical,L"垂直翻转（少数采集卡上下颠倒时使用）",innerX,388,innerW);

        page=5;
        pageHeader(L"声音",L"采集卡声音的监听、同步与格式。");
        card(88,152,L"输出");
        label(L"播放设备",innerX,126,140);combo(AudioOut,fieldX,126,fw);
        label(L"音量（%）",innerX,164,140);edit(Volume,L"45",fieldX,164,half);
        toggle(MuteToggle,L"静音",x2,165,half);
        toggle(Stereo,L"强制混音为立体声（5.1 / 7.1 设备接耳机时）",innerX,202,innerW);
        card(252,118,L"声画同步");
        label(L"同步方式",innerX,290,140);combo(AudioSyncBox,fieldX,290,fw);
        label(L"手动偏移（ms）",innerX,328,140);edit(AudioOffset,L"0",fieldX,328,half);
        text(x2,328,half,30,L"范围 −250～250",TxSmall);
        card(382,104,L"采集音频格式");
        label(L"格式",innerX,420,140);combo(Ingress,fieldX,420,fw);
        text(innerX,456,innerW,18,L"重新连接后生效。Dolby / DTS 直通能否协商取决于采集卡与主机。",TxSmall);
        text(cardX+4,500,cardW-8,44,L"",TxStatus,AudioState);

        page=6;
        pageHeader(L"显示与界面",L"呈现节奏、HDR 输出与悬浮信息。");
        card(88,190,L"显示同步");
        label(L"显示同步",innerX,126,140);combo(DisplaySyncBox,fieldX,126,fw);
        label(L"输出帧率上限",innerX,164,140);combo(OutRate,fieldX,164,half);edit(OutFps,L"60",x2,164,half);
        toggle(LowQueue,L"低延迟队列（NVIDIA 上同时开启驱动低延迟）",innerX,202,innerW);
        toggle(Vrr,L"可变刷新率（G-SYNC / FreeSync）",innerX,232,innerW);
        card(290,110,L"HDR");
        label(L"HDR 输出",innerX,328,140);combo(HdrOut,fieldX,328,fw);
        toggle(ForceSdr,L"强制 SDR 预览（保留信号的 HDR 信息）",innerX,364,innerW);
        card(412,104,L"界面");
        toggle(Osd,L"悬停控件时显示视频信息",innerX,450,innerW);
        toggle(Info,L"常显视频信息（不展开工具栏）",innerX,480,innerW);

        sizeCombos();
        page=0;syncForm();switchPage(0);
    }
    void setToggle(int id,bool value){
        toggles[id]=value;if(HWND h=ctrl(id))InvalidateRect(h,nullptr,FALSE);
    }
    bool toggled(int id){return toggles[id];}
    static bool isToggle(int id){return std::find(std::begin(toggleIds),std::end(toggleIds),id)!=std::end(toggleIds);}

    // ---- capture format selection ----
    struct FormatList {std::vector<veyra::source::CaptureFormat> formats;std::wstring note;};
    std::map<std::wstring,FormatList> formatLists;
    const Options& formOptions()const{return draft?*draft:win.options_;}
    std::wstring formFormatKey()const{
        const int res=chosenValue(CapRes,-1);
        return res==-1?L"":res==-2?formOptions().formatKey:chosenKey(CapPixel);
    }
    const FormatList& formFormats()const{
        static const FormatList pending{{},L"正在读取此设备的采集格式…"};
        auto it=formatLists.find(formOptions().deviceId);
        return it==formatLists.end()?pending:it->second;
    }
    void beginForm(){draft=win.options_;syncForm();}
    void endForm(){
        draft.reset();
        win.notify(Action::EndSettingsPreview);
        std::erase_if(formatLists,[&](const auto& e){return e.first!=win.options_.deviceId;});
    }
    const veyra::source::CaptureFormat* currentFormat(const std::wstring& key)const{
        return key.empty()?nullptr:veyra::source::selectCaptureFormat(formFormats().formats,-1,key);
    }
    void syncFormats(const std::wstring& key){
        using namespace veyra::source;
        const auto& [formats,formatNote]=formFormats();
        const auto* current=currentFormat(key);
        std::vector<Choice> res{{-1,L"",L"自动（推荐，最高清晰度与帧率）"}};
        for(const auto& o:captureResolutionOptions(formats))res.push_back({0,o.id,o.label});
        if(!key.empty()&&!current){
            // Keep a saved format the list does not (yet) contain.
            res.push_back({-2,L"\x1",formats.empty()?L"已保存的格式（读取中…）":L"已保存的格式（当前设备未提供，连接时改用自动）"});
            setChoices(CapRes,res,-2);rebuildRates(nullptr);
            setFormText(CapNote,formatNote);return;
        }
        setChoices(CapRes,res,-1,current?captureResolutionId(*current):L"");
        rebuildRates(current);
        setFormText(CapNote,formats.empty()?(formatNote.empty()?L"未读到此设备的格式，可点“刷新设备”重试。":formatNote):formatNote);
    }
    void rebuildRates(const veyra::source::CaptureFormat* current){
        using namespace veyra::source;
        const auto& formats=formFormats().formats;
        std::vector<Choice> rates,pixels;
        if(current){
            auto all=captureFrameRateOptions(formats,current);
            for(const auto& o:captureVisibleFrameRates(all,captureFrameRateGroupId(*current),true))rates.push_back({0,o.id,o.label});
            for(const auto& o:capturePixelOptions(formats,current)){
                Choice c{0,o.id,o.label};
                if(o.disabled){c.disabled=true;c.note=L"播放器不支持此尺寸或像素布局";}
                else if(o.discouraged)c.note=L"压缩格式，画质与延迟较差";
                pixels.push_back(c);
            }
        }else{rates.push_back({0,L"",L"自动"});pixels.push_back({0,L"",L"自动"});}
        setChoices(CapRate,rates,0,current?captureFrameRateGroupId(*current):L"");
        setChoices(CapPixel,pixels,0,current?current->key:L"");
        EnableWindow(ctrl(CapRate),current!=nullptr);EnableWindow(ctrl(CapPixel),current!=nullptr);
    }
    // A new resolution or rate keeps the other axes when that combination exists.
    void retargetFormat(veyra::source::CaptureFormatAxis axis,const std::wstring& id){
        using namespace veyra::source;
        const auto& formats=formFormats().formats;
        const auto* current=currentFormat(chosenKey(CapPixel));
        const CaptureFormat* next=nullptr;
        if(axis==CaptureFormatAxis::Resolution){
            if(id.empty()){rebuildRates(nullptr);return;}
            next=retargetCaptureFormat(formats,current,axis,id);
            if(!next)next=captureDefaultFrameRate(formats,id);
        }else next=retargetCaptureFormat(formats,current,axis,id);
        if(next&&!next->supported){
            for(const auto& f:formats)if(captureResolutionId(f)==captureResolutionId(*next)&&captureFrameRateGroupId(f)==captureFrameRateGroupId(*next)&&f.supported){next=&f;break;}
        }
        rebuildRates(next);
    }

    // ---- per-backend choice lists ----
    std::vector<Choice> srList(){
        std::vector<Choice> out;
        for(const auto& c:capplayer::Capabilities::srChoices())out.push_back(capChoice(int(c.quality),c.label,"sr"+std::to_string(c.quality)));
        return out;
    }
    std::vector<Choice> targetList(){
        using T=veyra::pipeline::SrTarget;
        return {{int(T::Qhd),L"",L"2K（2560 × 1440）"},{int(T::Uhd4K),L"",L"4K（3840 × 2160）"},{int(T::Uhd5K),L"",L"5K"},
                {int(T::Uhd6K),L"",L"6K"},{int(T::Uhd7K),L"",L"7K"},{int(T::Uhd8K),L"",L"8K（7680 × 4320）"}};
    }
    std::wstring fgProviderText(veyra::engine::FrameGenerationBackend b){
        using B=veyra::engine::FrameGenerationBackend;
        switch(b){
        case B::Vfg:return caps&&caps->gpu().ampere?L"RTX 30 VFG 为实验兼容，支持 2X～8X，自行估算运动，不读取下方光流。":
                L"VFG 自行估算运动，不读取下方光流。支持 2X～8X 与混合质量档；6X～8X 为实验档。";
        case B::AmdFrc:return L"AMD 驱动自带的视频补帧（AMF FRC），只用前后两帧估算运动，固定 2X。";
        case B::XeSS:return L"Intel 显卡为原生路径；其他显卡 3X / 4X 为实验解锁。选择下方光流即启用；可取消“XeSS 使用所选光流”恢复默认。";
        case B::Dlss:break;
        default:return L"此补帧方式已移除，请重新选择。";
        }
        return L"NVIDIA RTX 补帧；倍率以运行库实际能力为准（RTX 40 最高 2X，RTX 50 最高 6X）。";
    }
    void rebuildMultipliers(veyra::engine::FrameGenerationBackend b,unsigned current){
        using B=veyra::engine::FrameGenerationBackend;
        const unsigned cap=caps&&hints?caps->fgMaxMultiplier(b,*hints):(b==B::Vfg?8u:6u);
        std::vector<Choice> list{{1,L"",L"关闭"}};
        for(unsigned m=2;m<=cap;++m){
            if(b==B::Dlss&&m==5)continue; // DLSS runtime exposes 2/3/4/6
            list.push_back({int(m),L"",std::to_wstring(m)+L"X"});
        }
        unsigned pick=current;
        if(pick>cap)pick=cap;
        if(b==B::Dlss&&pick==5)pick=4;
        setChoices(FgMult,list,int(pick));
        EnableWindow(ctrl(VfgQuality),b==B::Vfg);
        EnableWindow(ctrl(XessFlow),b==B::XeSS);
        setFormText(FgNote,fgProviderText(b));
    }
    void rebuildAaQuality(veyra::engine::AntiAliasMethod m,unsigned quality){
        using M=veyra::engine::AntiAliasMethod;
        std::vector<Choice> list;
        if(m==M::Fxaa)list={{0,L"",L"中"},{1,L"",L"高"},{2,L"",L"极高"}};
        else if(m==M::Smaa)list={{0,L"",L"低"},{1,L"",L"中"},{2,L"",L"高"},{3,L"",L"极高"}};
        else list={{0,L"",L"—"}};
        setChoices(AaQuality,list,int(std::min<unsigned>(quality,unsigned(list.size()-1))));
        EnableWindow(ctrl(AaTemporal),m==M::Smaa);
        EnableWindow(ctrl(AaMlaaThreshold),m==M::Mlaa);EnableWindow(ctrl(AaMlaaStrength),m==M::Mlaa);
    }
    void updateSrNote(){
        const int q=chosenValue(SrAlgo,2);
        std::wstring note;
        if(auto k=cap("sr"+std::to_string(q));k&&!k->available)note=k->reason;
        else if(q==0)note=L"DLSS 超分：时域重建，读取光流运动。";
        else if(veyra::engine::rtxVideoSr(unsigned(q)))note=L"RTX 视频超分：标准适合压缩视频，高码率保留细节，流媒体清理最强。";
        else if(q==int(veyra::engine::kVideoSrFsr))note=L"AMD FSR：跨厂商时域超分，可配合锐化。";
        else if(q==int(veyra::engine::kVideoSrNis))note=L"NVIDIA Image Scaling：空间放大与锐化，非 AI。";
        else if(veyra::engine::amdVideoSr(unsigned(q)))note=L"AMD VideoSR：AMD 驱动自带的视频超分。";
        setFormText(SrNote,note);
        EnableWindow(ctrl(DlssModel),q==0);EnableWindow(ctrl(FsrSharp),q==int(veyra::engine::kVideoSrFsr));
    }

    void syncDeviceList(const std::wstring& id){
        std::vector<Choice> list{{-1,L"",L"自动选择视频设备"}};
        for(const auto& d:win.devices_)list.push_back({0,d.first,d.second});
        if(!id.empty()&&std::none_of(win.devices_.begin(),win.devices_.end(),[&](const auto& d){return d.first==id;}))
            list.push_back({0,id,L"已选择的视频设备（未连接）"});
        setChoices(Dev,std::move(list),-1,id);
    }
    void syncAudioInputs(int mode,const std::wstring& path){
        std::vector<Choice> list{{capui::kAudioAuto,L"",L"自动匹配采集卡音频"},{capui::kAudioFromVideo,L"",L"使用视频设备自带的音频"},{capui::kAudioOff,L"",L"关闭采集音频"}};
        for(const auto& a:audioInputs)list.push_back({capui::kAudioDevice,a.first,a.second});
        if(mode==capui::kAudioDevice&&std::none_of(audioInputs.begin(),audioInputs.end(),[&](const auto& a){return a.first==path;}))
            list.push_back({capui::kAudioDevice,path,L"上次选择的音频输入（未连接）",L"插回设备后自动使用；连接时暂时静音"});
        setChoices(CapAudio,std::move(list),mode,mode==capui::kAudioDevice?path:L"");
    }
    void updateNrNote(){
        auto c=chosen(NrRuntimeBox);
        setFormText(NrNote,!c?L"":c->disabled?c->note:caps?L"运行库就绪":L"");
    }
    void syncForm(){
        if(!win.settings_)return;
        using namespace veyra::engine;
        sync=true;
        const auto& o=formOptions();const auto& s=o.settings;
        // Device and capture.
        syncDeviceList(o.deviceId);
        syncFormats(o.formatKey);
        syncAudioInputs(o.audio,o.audioPath);
        setChoices(CapSpace,{{0,L"",L"传输：自动"},{1,L"",L"PQ（HDR10）"},{2,L"",L"HLG"},{3,L"",L"BT.709（SDR）"}},int(o.colorSpace));
        setChoices(CapRange,{{0,L"",L"范围：自动"},{1,L"",L"有限范围（16–235）"},{2,L"",L"完整范围（0–255）"}},int(o.colorRange));
        setText(ctrl(Profile),o.profile);
        // Denoise / NR / AA.
        setToggle(Denoise,s.videoDenoiseEnabled);
        setText(ctrl(DnLuma),std::to_wstring(int(std::lround(s.videoDenoise.luma*100))));
        setText(ctrl(DnChroma),std::to_wstring(int(std::lround(s.videoDenoise.chroma*100))));
        setToggle(Nr,s.nr);
        setChoices(NrRuntimeBox,{capChoice(2,L"社区 SF · RTX 20～50","nr2"),
                              capChoice(3,L"NVIDIA 原版 · RTX 50","nr3"),
                              capChoice(4,L"AMD NR · RX 7000 / 9000","nr4")},int(currentNrRuntime(s.nrRuntime)));
        setText(ctrl(NrIntensity),std::to_wstring(int(std::lround(s.model.intensity*100))));
        updateNrNote();
        setToggle(Aa,s.antiAlias.enabled);
        setChoices(AaMethod,{{0,L"",L"FXAA"},{1,L"",L"SMAA"},{2,L"",L"MLAA"},capChoice(3,L"DLAA（NVIDIA RTX）","dlaa")},int(s.antiAlias.method));
        rebuildAaQuality(s.antiAlias.method,s.antiAlias.quality);
        setText(ctrl(AaMlaaThreshold),number(s.antiAlias.mlaaThreshold,2));setText(ctrl(AaMlaaStrength),number(s.antiAlias.mlaaStrength,2));
        setChoices(AaTemporal,{{0,L"",L"关闭"},{1,L"",L"T2x（实验）"},{2,L"",L"4x（实验）"}},int(s.antiAlias.temporal));
        // Super resolution.
        setToggle(SrOn,s.sr);
        setChoices(SrAlgo,srList(),int(currentVideoSrQuality(s.videoSrQuality)));
        setChoices(SrTarget,targetList(),int(s.srTarget));
        setChoices(DlssModel,{{0,L"",L"DLSS 4 · K"},{1,L"",L"DLSS 4.5 · M"},{2,L"",L"DLSS 4.5 · L"}},int(s.dlssSrModel));
        setText(ctrl(FsrSharp),std::to_wstring(s.fsrSrSharpness));
        setToggle(SmartSr,s.smartSr);
        updateSrNote();
        setToggle(VideoHdr,s.videoHdr.enabled);
        if(auto k=cap("hdr");k&&!k->available)setFormText(HdrNote,k->reason);else setFormText(HdrNote,L"");
        setToggle(DualSr,s.dualSrEnabled);
        setChoices(DualQuality,srList(),int(currentVideoSrQuality(s.dualSrQuality)));
        setChoices(DualTarget,targetList(),int(s.dualSrTarget));
        // Frame generation.
        {
            std::vector<Choice> list;
            for(const auto& c:capplayer::Capabilities::fgChoices()){
                list.push_back(capChoice(int(c.backend),c.label,c.id));
            }
            setChoices(FgBackend,list,int(s.frameGenerationBackend));
        }
        rebuildMultipliers(s.frameGenerationBackend,s.multiplier>1?s.multiplier:1);
        setChoices(VfgQuality,{{0,L"",L"低"},{1,L"",L"中"},{2,L"",L"高"},{3,L"",L"高 + 中（混合）"},{4,L"",L"高 + 低（混合）"},{5,L"",L"中 + 低（混合）"}},int(s.vfgQuality));
        setChoices(FlowBackend,{capChoice(0,L"NVIDIA 光流（NVOF）","flow0"),capChoice(1,L"AMD FidelityFX 光流","flow1"),capChoice(2,L"GPU DIS 光流（通用）","flow2")},int(s.opticalFlowBackend));
        setChoices(ContentBox,{{int(ContentRate::Transport),L"",L"按传输帧率"},{int(ContentRate::Auto),L"",L"自动识别重复帧"},
                            {int(ContentRate::Capture60To30),L"",L"采集 60 → 30（主机 30 帧游戏）"},{int(ContentRate::Capture60To30Original),L"",L"采集 60 → 30 · 保留原帧"}},
                    int(currentContentRate(s.content)));
        setToggle(FgAdaptive,s.fgAdaptive);setToggle(Pacing,s.pacingRepair);setToggle(MotionRefine,s.fgMotionRefine);setToggle(HudLock,s.hudLock);
        setToggle(XessFlow,s.fgMotion==MotionSource::OpticalFlow);
        setToggle(DlssgLite,s.dlssgLite);
        if(HWND lite=ctrl(DlssgLite))EnableWindow(lite,!caps||caps->available("dlssglite"));setToggle(VfgAuto,s.vfgAutoRegulate);setToggle(FgStrict,s.fgStrictAdmission);
        // Colour.
        setToggle(ColorOn,s.color.enabled);
        const float colorValues[]={s.color.exposure,s.color.contrast,s.color.highlights,s.color.shadows,s.color.whites,s.color.blacks,
            s.color.temperature,s.color.tint,s.color.vibrance,s.color.saturation,s.color.texture,s.color.clarity,s.color.dehaze};
        for(int i=0;i<13;++i)setText(ctrl(ColExposure+i),trimmed(colorValues[i],3));
        setToggle(FlipVertical,s.captureFlipVertical);
        // Sound.
        {
            std::vector<Choice> list{{0,L"",L"系统默认播放设备"}};
            for(const auto& a:audioOutputs)list.push_back({1,a.first,a.second});
            if(!o.outputId.empty()&&std::none_of(audioOutputs.begin(),audioOutputs.end(),[&](const auto& a){return a.first==o.outputId;}))
                list.push_back({1,o.outputId,L"上次选择的播放设备（未连接）",L"设备回来后自动切回；期间使用系统默认"});
            setChoices(AudioOut,list,0,o.outputId);
        }
        setText(ctrl(Volume),std::to_wstring((int)std::lround(100*o.volume)));
        setToggle(MuteToggle,o.mute);setToggle(Stereo,o.forceStereo);
        setChoices(AudioSyncBox,{{int(AudioSyncMode::Automatic),L"",L"自动（按画面处理延迟补偿）"},{int(AudioSyncMode::Manual),L"",L"手动偏移"},{int(AudioSyncMode::Off),L"",L"关闭"}},int(s.audioSync));
        setText(ctrl(AudioOffset),std::to_wstring(s.audioOffsetMs));
        setChoices(Ingress,{{0,L"",std::wstring(captureAudioIngressName(CaptureAudioIngress::Auto))},
                            {1,L"",std::wstring(captureAudioIngressName(CaptureAudioIngress::PcmOnly))},
                            {2,L"",std::wstring(captureAudioIngressName(CaptureAudioIngress::BitstreamPreferred))}},int(s.captureAudio));
        setFormText(AudioState,win.status_.audioMessage);
        // Display.
        const auto& p=o.presentation;
        setChoices(DisplaySyncBox,{{int(DisplaySync::Automatic),L"",L"自动"},{int(DisplaySync::Vsync),L"",L"垂直同步"},{int(DisplaySync::Tearing),L"",L"允许撕裂（最低延迟）"}},int(p.display));
        setChoices(OutRate,{{int(OutputRateMode::Off),L"",L"不限制"},{int(OutputRateMode::FollowDisplay),L"",L"跟随显示器"},{int(OutputRateMode::Custom),L"",L"自定义"}},int(p.outputRate));
        setText(ctrl(OutFps),trimmed(p.customFps,3));
        setToggle(LowQueue,p.enabled||p.nvidiaLowLatency!=NvidiaLowLatency::Off);setToggle(Vrr,p.variableRefresh);
        setChoices(HdrOut,{{int(HdrOutputMode::Hdr10),L"",L"HDR10"},{int(HdrOutputMode::ScRgb),L"",L"scRGB（线性）"}},int(s.hdrOutputMode));
        setToggle(ForceSdr,s.forceSdrPreview);
        setToggle(Osd,o.showOsd);setToggle(Info,o.persistentInfo);
        sync=false;
    }
    void selectDevice(bool changedDevice){
        Options preview=formOptions();
        preview.deviceId=chosenKey(Dev);
        std::wstring profile=getText(ctrl(Profile));
        preview.profile=changedDevice?L"":profile.empty()?L"默认":profile;
        preview.formatKey.clear();
        if(win.callback_)win.callback_(Action::PreviewDevice,preview);
    }
    bool readNumber(int id,double minimum,double maximum,double& value,bool integer,int pageOf){
        auto str=getText(ctrl(id));wchar_t* end=nullptr;
        value=std::wcstod(str.c_str(),&end);
        bool parsed=end!=str.c_str();
        while(*end&&std::iswspace(*end))++end;
        if(parsed&&!*end&&std::isfinite(value)&&value>=minimum&&value<=maximum&&(!integer||value==std::trunc(value)))return true;
        switchPage(pageOf);SetFocus(ctrl(id));SendMessageW(ctrl(id),EM_SETSEL,0,-1);
        auto msg=L"请输入有效数值，范围 "+number(minimum,integer?0:2)+L" 至 "+number(maximum,integer?0:2)+L"。";
        MessageBoxW(win.settings_,msg.c_str(),L"参数无效",MB_OK|MB_ICONINFORMATION);return false;
    }
    bool applyForm(){
        using namespace veyra::engine;
        Options next=formOptions();
        auto& s=next.settings;
        auto profile=getText(ctrl(Profile));if(profile.empty())profile=L"默认";
        if(profile!=next.profile){
            switchPage(0);MessageBoxW(win.settings_,L"请先点击“切换 / 新建档”，再编辑此档的设置。",L"配置档",MB_OK);return false;
        }
        double v=0;
        // Capture connection.
        if((!next.deviceId.empty()&&std::none_of(win.devices_.begin(),win.devices_.end(),[&](const auto& d){return d.first==next.deviceId;})) ||
           (next.deviceId.empty()&&!win.options_.deviceId.empty())){
            switchPage(0);MessageBoxW(win.settings_,L"设备列表已改变，请重新选择视频设备。",L"设备与采集",MB_OK|MB_ICONINFORMATION);return false;
        }
        if(const int res=chosenValue(CapRes,-1);res==-1)next.formatKey.clear();
        else if(res!=-2){
            // Formats belong to the draft device. A late answer for another
            // device must never attach its key to this request.
            next.formatKey=chosenKey(CapPixel);
            const auto* f=currentFormat(next.formatKey);
            if(!f||!f->supported){
                switchPage(0);MessageBoxW(win.settings_,L"请选择当前设备支持的分辨率、帧率和像素格式，或改用自动。",L"采集格式",MB_OK|MB_ICONINFORMATION);return false;
            }
        } // -2: keep this draft profile's saved key
        next.audio=chosenValue(CapAudio,capui::kAudioAuto);next.audioPath=next.audio==capui::kAudioDevice?chosenKey(CapAudio):L"";
        next.colorSpace=unsigned(chosenValue(CapSpace));next.colorRange=unsigned(chosenValue(CapRange));
        // Denoise / NR / AA.
        s.videoDenoiseEnabled=toggled(Denoise);
        if(!readNumber(DnLuma,0,100,v,true,1))return false; s.videoDenoise.luma=float(v/100);
        if(!readNumber(DnChroma,0,100,v,true,1))return false; s.videoDenoise.chroma=float(v/100);
        s.nr=toggled(Nr);s.nrRuntime=NrRuntime(chosenValue(NrRuntimeBox,2));
        for(uint32_t i=0;i<s.nrLayerCount&&i<s.nrLayers.size();++i)s.nrLayers[i].runtime=s.nrRuntime;
        if(!readNumber(NrIntensity,0,100,v,true,1))return false; s.model.intensity=float(v/100);
        s.antiAlias.enabled=toggled(Aa);s.antiAlias.method=AntiAliasMethod(chosenValue(AaMethod,1));
        s.antiAlias.quality=uint8_t(chosenValue(AaQuality));
        if(!readNumber(AaMlaaThreshold,.02,.30,v,false,1))return false; s.antiAlias.mlaaThreshold=float(v);
        if(!readNumber(AaMlaaStrength,0,1,v,false,1))return false; s.antiAlias.mlaaStrength=float(v);
        s.antiAlias.temporal=s.antiAlias.method==AntiAliasMethod::Smaa?AntiAliasTemporal(chosenValue(AaTemporal)):AntiAliasTemporal::Off;
        // Super resolution.
        s.sr=toggled(SrOn);s.videoSrQuality=uint32_t(chosenValue(SrAlgo,int(kDefaultVideoSrQuality)));
        s.srTarget=veyra::pipeline::SrTarget(chosenValue(SrTarget,1));s.dlssSrModel=uint32_t(chosenValue(DlssModel));
        if(!readNumber(FsrSharp,0,100,v,true,2))return false; s.fsrSrSharpness=uint32_t(v);
        s.smartSr=toggled(SmartSr)&&ngxVideoSr(s.videoSrQuality);
        s.videoHdr.enabled=toggled(VideoHdr);
        s.dualSrEnabled=toggled(DualSr);s.dualSrQuality=uint32_t(chosenValue(DualQuality,int(kDefaultVideoSrQuality)));
        s.dualSrTarget=veyra::pipeline::SrTarget(chosenValue(DualTarget,1));
        if(s.dualSrEnabled&&s.srPrescale==veyra::pipeline::SrPrescale::Off)s.srPrescale=veyra::pipeline::SrPrescale::P1080;
        // Frame generation.
        s.frameGenerationBackend=FrameGenerationBackend(chosenValue(FgBackend,0));
        s.multiplier=uint32_t(std::max(1,chosenValue(FgMult,1)));
        if(s.multiplier>1)next.lastMultiplier=s.multiplier;
        s.vfgQuality=uint32_t(chosenValue(VfgQuality,1));
        s.opticalFlowBackend=OpticalFlowBackend(chosenValue(FlowBackend,2));
        if(s.frameGenerationBackend==FrameGenerationBackend::XeSS){
            if(toggled(XessFlow))s.fgMotion=MotionSource::OpticalFlow;
            else if(s.fgMotion==MotionSource::OpticalFlow)s.fgMotion=MotionSource::Automatic;
        }
        s.content=ContentRate(chosenValue(ContentBox,0));
        s.fgAdaptive=toggled(FgAdaptive);s.pacingRepair=toggled(Pacing);s.fgMotionRefine=toggled(MotionRefine);s.hudLock=toggled(HudLock);
        s.dlssgLite=toggled(DlssgLite);s.vfgAutoRegulate=toggled(VfgAuto);s.fgStrictAdmission=toggled(FgStrict);
        // Colour.
        s.color.enabled=toggled(ColorOn);
        float* colorFields[]={&s.color.exposure,&s.color.contrast,&s.color.highlights,&s.color.shadows,&s.color.whites,&s.color.blacks,
            &s.color.temperature,&s.color.tint,&s.color.vibrance,&s.color.saturation,&s.color.texture,&s.color.clarity,&s.color.dehaze};
        for(int i=0;i<13;++i){
            if(!readNumber(ColExposure+i,i==0?-5:-100,i==0?5:100,v,false,4))return false;
            *colorFields[i]=float(v);
        }
        s.captureFlipVertical=toggled(FlipVertical);
        // Sound.
        next.outputId=chosenKey(AudioOut);next.mute=toggled(MuteToggle);next.forceStereo=toggled(Stereo);
        if(!readNumber(Volume,0,100,v,true,5))return false; next.volume=float(v/100);
        s.audioSync=AudioSyncMode(chosenValue(AudioSyncBox));
        if(!readNumber(AudioOffset,-250,250,v,true,5))return false; s.audioOffsetMs=int32_t(v);
        s.captureAudio=CaptureAudioIngress(chosenValue(Ingress));
        // Display.
        auto& p=next.presentation;
        p.display=DisplaySync(chosenValue(DisplaySyncBox,2));p.outputRate=OutputRateMode(chosenValue(OutRate));
        if(!readNumber(OutFps,1,1000,v,false,6))return false; p.customFps=v;
        // DXGI low queue on every GPU; NVIDIA additionally gets its driver low-latency mode.
        p.enabled=toggled(LowQueue);p.nvidiaLowLatency=p.enabled?NvidiaLowLatency::On:NvidiaLowLatency::Off;p.variableRefresh=toggled(Vrr);
        s.hdrOutputMode=HdrOutputMode(chosenValue(HdrOut));s.forceSdrPreview=toggled(ForceSdr);
        next.showOsd=toggled(Osd);next.persistentInfo=toggled(Info);
        if(auto error=s.validate();!error.empty()){
            MessageBoxW(win.settings_,(L"设置组合无效："+std::wstring(error.begin(),error.end())).c_str(),L"设置",MB_OK|MB_ICONINFORMATION);return false;
        }
        win.setOptions(next);win.notify(Action::ApplyOptions);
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
            const int r=dock.bottom-dock.top>px(70)?px(13):(dock.bottom-dock.top)/2;
            const int cx=std::clamp(int(q.x),r,std::max(r,int(dock.right-dock.left)-r));
            const int cy=std::clamp(int(q.y),r,std::max(r,int(dock.bottom-dock.top)-r));
            if((q.x-cx)*(q.x-cx)+(q.y-cy)*(q.y-cy)<=r*r)return true;
        }
        if(edgeAt(p)!=HTCLIENT)return false;
        RECT player{};GetWindowRect(win.root_,&player);
        return PtInRect(&player,p)&&p.y<player.top+px(titleHeight);
    }
    void observe(POINT p,bool mayReveal) {
        if(movingOrSizing||IsIconic(win.root_))return;
        // The modeless sheet is part of the dock. Do not hide its anchor while
        // the user is over the sheet or a native combo's separate list HWND.
        if(floatingSettings&&IsWindowVisible(win.settings_)){overControls=true;return;}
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
        if(floatingSettings&&IsWindowVisible(win.settings_))win.showMenu(true);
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
            if(event==CBN_CLOSEUP||event==CBN_DROPDOWN){if(HWND c=ctrl(id))InvalidateRect(c,nullptr,FALSE);return;}
            if(event==CBN_SELCHANGE){
                if(HWND c=ctrl(id))InvalidateRect(c,nullptr,FALSE);
                if(sync)return;
                if(!acceptSelection(id))return;
                using veyra::source::CaptureFormatAxis;
                switch(id){
                case Dev:selectDevice(true);break;
                case CapRes:if(chosenValue(CapRes,-1)!=-2)retargetFormat(CaptureFormatAxis::Resolution,chosenValue(CapRes,-1)==-1?L"":chosenKey(CapRes));break;
                case CapRate:retargetFormat(CaptureFormatAxis::FrameRate,chosenKey(CapRate));break;
                case FgBackend:rebuildMultipliers(veyra::engine::FrameGenerationBackend(chosenValue(FgBackend)),unsigned(std::max(1,chosenValue(FgMult,1))));break;
                // XeSS normally supplies its own motion. Explicitly choosing
                // a provider opts in; the vendor toggle restores Automatic.
                case FlowBackend:if(IsWindowEnabled(ctrl(XessFlow)))setToggle(XessFlow,true);break;
                case AaMethod:rebuildAaQuality(veyra::engine::AntiAliasMethod(chosenValue(AaMethod,1)),unsigned(chosenValue(AaQuality)));break;
                case SrAlgo:updateSrNote();break;
                case NrRuntimeBox:updateNrNote();break;
                default:break;
                }
                return;
            }
        }
        // A fast second click on an owner-drawn button arrives as BN_DOUBLECLICKED.
        if(isToggle(id)){if(win.settings_&&(event==BN_CLICKED||event==BN_DOUBLECLICKED))setToggle(id,!toggles[id]);return;}
        if(event!=BN_CLICKED)return;
        switch(id){
        case Shot:win.notify(Action::Snapshot);break;
        case Record:win.notify(Action::ToggleRecord);break;
        case Source:win.openSettings(0,true,Dev);break;
        case Resolution:win.openSettings(0,true,CapRes);break;
        case FrameRate:win.openSettings(0,true,CapRate);break;
        case Noise:{
            if(!o.settings.nr&&caps){
                const auto key="nr"+std::to_string(int(veyra::engine::currentNrRuntime(o.settings.nrRuntime)));
                if(!caps->available(key)){win.openSettings(1,true,NrRuntimeBox);break;}
            }
            o.settings.nr=!o.settings.nr;reflectDock(Noise);win.notify(Action::ApplyOptions);break;
        }
        case Sr:
            if(!o.settings.sr&&caps&&!caps->available("sr"+std::to_string(veyra::engine::currentVideoSrQuality(o.settings.videoSrQuality)))){
                win.openSettings(2,true,SrAlgo);break;
            }
            o.settings.sr=!o.settings.sr;reflectDock(Sr);win.notify(Action::ToggleSuperResolution);break;
        case Flow:
            if(o.settings.multiplier>1){o.lastMultiplier=o.settings.multiplier;o.settings.multiplier=1;}
            else{
                if(caps&&!caps->available(capplayer::Capabilities::fgId(o.settings.frameGenerationBackend))){win.openSettings(3,true,FgBackend);break;}
                unsigned m=std::max(2u,o.lastMultiplier);
                if(caps&&hints)m=std::min(m,caps->fgMaxMultiplier(o.settings.frameGenerationBackend,*hints));
                if(o.settings.frameGenerationBackend==veyra::engine::FrameGenerationBackend::Dlss&&m==5)m=4;
                o.settings.multiplier=std::max(2u,m);
            }
            reflectDock(Flow);win.notify(Action::ToggleFrameGeneration);break;
        case Mute:o.mute=!o.mute;reflectDock(Mute);win.notify(Action::ToggleMute);break;
        case VolDown:case VolUp:o.volume=std::clamp(o.volume+(id==VolUp?.05f:-.05f),0.f,1.f);reflectDock(id);win.notify(Action::ApplyOptions);break;
        case Full:win.setFullscreen(!win.fullscreen_);win.notify(Action::ToggleFullscreen);break;
        case Settings:win.openSettings();break;
        case SwitchProfile:selectDevice(false);break;
        case Rescan:if(win.callback_){Options p=formOptions();p.formatKey=formFormatKey();win.callback_(Action::Refresh,p);}break;
        case Folder:win.notify(Action::ChooseFolder);break;
        case Apply:if(!applyForm())return;
            [[fallthrough]];
        case Cancel:endForm();ShowWindow(win.settings_,SW_HIDE);SetFocus(win.root_);break;
        default:
            if(id>=TabDev&&id<TabDev+pageCount){switchPage(id-TabDev);break;}
            return;
        }
        checkLeave();
        if(win.menu_)InvalidateRect(win.menu_,nullptr,FALSE);
    }
    // Dock changes while the modeless settings form is open: update its
    // fields too, so Apply does not write the stale form values back.
    void reflectDock(int id){
        if(!win.settings_||!IsWindowVisible(win.settings_))return;
        const auto& o=win.options_;
        if(draft&&(draft->deviceId!=o.deviceId||draft->profile!=o.profile))return;
        const bool wasSync=sync;sync=true;
        if(id==Sr)setToggle(SrOn,o.settings.sr);
        if(id==Noise)setToggle(Nr,o.settings.nr);
        if(id==Mute)setToggle(MuteToggle,o.mute);
        if(id==VolDown||id==VolUp)setText(ctrl(Volume),std::to_wstring((int)std::lround(100*o.volume)));
        if(id==Flow)rebuildMultipliers(veyra::engine::FrameGenerationBackend(chosenValue(FgBackend,int(o.settings.frameGenerationBackend))),
                                      std::max(1u,o.settings.multiplier));
        sync=wasSync;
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
        static const wchar_t* tips[]={L"选择视频设备；可一并设置分辨率、帧率、像素格式与采集音频",L"设置采集分辨率与帧率",L"设置采集帧率与像素格式",
            L"左键开关超分；右键设置算法与目标分辨率",L"左键开关补帧；右键设置方式、倍率与质量",L"左键开关 AI 降噪；右键设置运行库与强度",
            L"将当前画面保存为 PNG（不含 OSD）",L"录制处理后的画面与声音（再次点击停止）",L"左键静音；右键设置声音",L"减小音量",
            L"增大音量",L"全屏游玩（F11）",L"全部设置（F2）"};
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
    dw=std::min(std::max(w-px(12),1),dw);
    const int dh=std::min(px(dw<px(700)?110:57),h);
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
    if(settings_&&impl_->floatingSettings&&IsWindowVisible(settings_))impl_->fitSettings(windowDpi(menu_),v,false);
}
void Window::setCapabilities(const capplayer::Capabilities* caps,const capplayer::FgRuntimeHints* hints){
    impl_->caps=caps;impl_->hints=hints;
    if(settings_&&!IsWindowVisible(settings_))impl_->syncForm();
}
void Window::setOptions(const Options&o){
    options_=o;
    if(!menu_)return;
    // A visible form keeps what the user is editing; engine rollbacks reach it on next open.
    if(settings_&&!IsWindowVisible(settings_))impl_->syncForm();
    InvalidateRect(menu_,nullptr,FALSE);impl_->updateVisibility();
}
void Window::setPreviewOptions(const Options& o){
    if(!impl_->draft)return; // a reply after Cancel must not reopen the form
    impl_->draft=o;
    // A previously previewed device could have been reconnected or changed
    // its modes. Never display a pre-switch list while its probe is pending.
    if(o.deviceId!=options_.deviceId)impl_->formatLists.erase(o.deviceId);
    impl_->syncForm();
}
void Window::setStatus(const Status&s){
    bool audioChange=s.audioMessage!=status_.audioMessage;
    bool changedState=s.live!=status_.live || s.message!=status_.message;
    bool changedDock=s.recording!=status_.recording || s.flowActive!=status_.flowActive || s.srActive!=status_.srActive ||
        s.nrActive!=status_.nrActive || s.sourceFps!=status_.sourceFps;
    status_=s;
    if(!menu_)return;
    if(changedState){impl_->updateVisibility();InvalidateRect(impl_->empty,nullptr,FALSE);}
    if(changedDock)InvalidateRect(menu_,nullptr,FALSE);
    if(IsWindowVisible(osd_))InvalidateRect(osd_,nullptr,FALSE);
    if(audioChange&&settings_)impl_->setFormText(AudioState,s.audioMessage);
}
void Window::setDevices(const Devices& d){
    if(devices_==d)return;
    devices_=d;
    if(settings_)impl_->syncDeviceList(impl_->formOptions().deviceId);
}
void Window::setFormats(const std::vector<veyra::source::CaptureFormat>& f,const std::wstring& note){
    setFormatsFor(options_.deviceId,f,note);
}
void Window::setFormatsFor(const std::wstring& device,const std::vector<veyra::source::CaptureFormat>& f,const std::wstring& note){
    impl_->formatLists[device]={f,note};
    if(device==impl_->formOptions().deviceId){
        // Keep an edited format across rescans; the profile value is only
        // the initial selection, not a source of truth while the form is open.
        const auto key=settings_&&impl_->draft?impl_->formFormatKey():impl_->formOptions().formatKey;
        if(impl_->draft)impl_->draft->formatKey=key;
        if(settings_)impl_->syncFormats(key);
    }
    if(menu_)InvalidateRect(menu_,nullptr,FALSE);
}
void Window::setAudioInputs(const Devices& i){
    if(impl_->audioInputs==i)return;
    impl_->audioInputs=i;
    if(settings_){
        const auto& o=impl_->formOptions();
        const int mode=impl_->draft?impl_->chosenValue(CapAudio,o.audio):o.audio;
        const auto path=impl_->draft?impl_->chosenKey(CapAudio):o.audioPath;
        impl_->syncAudioInputs(mode,path);
    }
}
void Window::setAudioOutputs(const Devices& o){
    impl_->audioOutputs=o;
    if(settings_&&!IsWindowVisible(settings_))impl_->syncForm();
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
void Window::openSettings(int page,bool floating,int focus){
    if(!settings_)impl_->createSettings();
    if(!settings_)return;
    const bool visible=IsWindowVisible(settings_)!=FALSE;
    if(!visible)impl_->beginForm();
    if(floating!=impl_->floatingSettings){
        impl_->floatingSettings=floating;
        SetWindowLongPtrW(settings_,GWL_STYLE,WS_POPUP|WS_CLIPCHILDREN|(visible?WS_VISIBLE:0)|(floating?0:WS_CAPTION|WS_SYSMENU));
        SetWindowLongPtrW(settings_,GWL_EXSTYLE,WS_EX_CONTROLPARENT|(floating?WS_EX_TOOLWINDOW:WS_EX_DLGMODALFRAME));
        SetWindowPos(settings_,nullptr,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
    RECT anchor{};GetWindowRect(root_,&anchor);
    impl_->fitSettings(windowDpi(root_),anchor,true);
    impl_->switchPage(page<0?impl_->page:page);
    if(floating)showMenu(true);
    ShowWindow(settings_,SW_SHOW);SetForegroundWindow(settings_);
    if(focus==CapRate&&!IsWindowEnabled(impl_->ctrl(CapRate))){
        focus=CapRes;
        if(impl_->formFormats().formats.size())impl_->setFormText(CapNote,L"请先选择分辨率，再选择该分辨率支持的帧率。");
    }
    SetFocus(impl_->ctrl(focus?focus:TabDev+impl_->page));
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
            if(m.message==WM_KEYDOWN && m.wParam==VK_F2){openSettings();continue;}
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
            int id=wp==VK_F11?Full:wp==VK_F2?Settings:wp=='M'?Mute:wp=='P'?Shot:wp=='R'?Record:0;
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
    case WM_DRAWITEM:
        if(h==self->settings_&&lp){
            auto& d=*(DRAWITEMSTRUCT*)lp;
            if(i.drawButton(d)||i.drawComboItem(d))return TRUE;
        }break;
    case WM_MEASUREITEM:if(h==self->settings_&&lp&&i.measureComboItem(*(MEASUREITEMSTRUCT*)lp))return TRUE;break;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:
        if(h==self->settings_){SetBkColor((HDC)wp,sBg);SetTextColor((HDC)wp,sText);return (LRESULT)i.bgBrush;}break;
    case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:
        // Edits sit inside painted fields; the combo drop-down list matches.
        if(h==self->settings_){SetBkColor((HDC)wp,sField);SetTextColor((HDC)wp,sText);return (LRESULT)i.fieldBrush;}break;
    case WM_COMMAND:
        if(h==self->settings_){if(LOWORD(wp)==IDCANCEL)i.command(Cancel,0);else if(LOWORD(wp)==IDOK)i.command(Apply,0);else i.command(LOWORD(wp),HIWORD(wp));return 0;}break;
    case WM_CLOSE:if(h==self->settings_){i.command(Cancel,0);return 0;}break;
    case WM_CONTEXTMENU:
        if(h==self->menu_){
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(pt.x==-1&&pt.y==-1)return 0;
            ScreenToClient(h,&pt);int index=i.indexAt(pt);
            if(index>=0)switch(dockIds[index]){
                case Source:case Resolution:case FrameRate:i.command(dockIds[index],0);break;
                case Sr:self->openSettings(2,true,SrAlgo);break;
                case Flow:self->openSettings(3,true,FgBackend);break;
                case Noise:self->openSettings(1,true,NrRuntimeBox);break;
                case Mute:self->openSettings(5,true,AudioOut);break;
                default:break;
            }
            return 0;
        }break;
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

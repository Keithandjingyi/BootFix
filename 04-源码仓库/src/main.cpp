#include "retire.h"
#include "view.h"
#include <stdexcept>
#include <thread>

namespace bf {
enum Control { Select=100, Report, Rescan, Help, Next, Fresh, Accept, Back, Start, Copy, Save, PartitionEntry, Follow, Exit };
constexpr UINT SCANNED=WM_APP+1, FINISHED=WM_APP+2, PROGRESS=WM_APP+3;
struct App {
    Model m;
    HWND win=nullptr;
    HFONT regular=nullptr;
    HBRUSH background=CreateSolidBrush(paper);
    int dpi=96;
    ~App() { if (regular) DeleteObject(regular); DeleteObject(background); }
    int px(int x) const { return MulDiv(x,dpi,96); }
    HWND get(int id) const { return GetDlgItem(win,id); }
    HWND add(int id,LPCWSTR type,Str caption,DWORD style,int x,int y,int w,int h) {
        HWND obj=CreateWindowExW(0,type,caption.c_str(),WS_CHILD|WS_TABSTOP|style,
            px(x),px(y),px(w),px(h),win,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
        if (!obj) throw std::runtime_error("control");
        SendMessageW(obj,WM_SETFONT,(WPARAM)regular,TRUE);
        return obj;
    }
    void makeButton(int id,Str text,int x,int w) { add(id,L"BUTTON",text,BS_OWNERDRAW,x,475,w,40); }
    void init() {
        regular=Drawing{nullptr,dpi}.font(15);
        HWND c=add(Select,L"COMBOBOX",L"",CBS_DROPDOWNLIST|CBS_NOINTEGRALHEIGHT|CBS_OWNERDRAWFIXED|
            CBS_HASSTRINGS|WS_VSCROLL,28,134,698,285);
        SendMessageW(c,CB_SETITEMHEIGHT,(WPARAM)-1,px(30));
        SendMessageW(c,CB_SETITEMHEIGHT,0,px(29));
        makeButton(Report,L"查看报告",28,119);
        makeButton(Rescan,L"重新检测",160,119);
        makeButton(Help,L"使用帮助",292,119);
        makeButton(Next,L"下一步 · 核对修复",530,196);
        add(Fresh,L"BUTTON",L"重新生成 BCD 配置（/c）",BS_AUTOCHECKBOX,31,333,665,30);
        add(Accept,L"BUTTON",L"我已核对目标，已备份重要数据。如使用 BitLocker，已准备好恢复密钥。",BS_AUTOCHECKBOX,31,411,694,35);
        HWND entry=add(PartitionEntry,L"EDIT",L"",WS_BORDER|ES_NUMBER|ES_CENTER,455,395,116,34);
        SendMessageW(entry,EM_SETLIMITTEXT,5,0);
        makeButton(Back,L"返回",28,119);
        makeButton(Start,L"确认并修复",530,196);
        makeButton(Copy,L"复制报告",405,145);
        makeButton(Save,L"保存报告",564,162);
        makeButton(Follow,L"核对同盘新建 ESP",312,203);
        makeButton(Exit,L"退出",530,196);
        HWND edit=add(200,L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_BORDER,28,142,698,313);
        SendMessageW(edit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(px(12),px(12)));
        SendMessageW(edit,EM_SETLIMITTEXT,512*1024,0);
    }
    void notice(const Str& text,UINT type=MB_ICONINFORMATION) const {
        MessageBoxW(win,text.c_str(),L"BootFix  ·  引导修复",MB_OK|type);
    }
    void nextButton() {
        auto p=m.current();
        int chosen=(int)SendMessageW(get(Select),CB_GETCURSEL,0,0);
        bool selected=chosen>=0 && chosen==m.selected+(m.choices.size()!=1?1:0);
        SetWindowTextW(get(Next),!m.data.admin?L"以管理员身份检测":
            p && p->create() ? (m.demo?L"演示新建 EFI":L"核对新建 EFI 方案"):
            p && p->rebuild() ? (m.demo?L"演示 ESP 原位重建":L"核对 ESP 原位重建"):
            m.demo?L"演示修复流程":L"下一步 · 核对修复");
        EnableWindow(get(Next),!m.data.admin || (selected && p && p->ready));
    }
    void redraw() {
        for (int i=Select;i<=Exit;++i) ShowWindow(get(i),SW_HIDE);
        ShowWindow(get(200),SW_HIDE);
        auto display=[this](std::initializer_list<int> ids){
            for (int i:ids) ShowWindow(get(i),SW_SHOWNA);
            SetFocus(get(*ids.begin()));
        };
        if (!m.busy) {
            switch (m.page) {
            case Page::Inspect: {
                HWND c=get(Select);
                SendMessageW(c,CB_RESETCONTENT,0,0);
                auto push=[c](const Str& s) {
                    if (SendMessageW(c,CB_ADDSTRING,0,(LPARAM)s.c_str())<0) throw std::runtime_error("list");
                };
                if (m.choices.size()!=1) push(m.demo?L"请选择故障演示案例":m.choices.empty()?L"暂无可选系统":L"请按磁盘编号、容量和盘符选择系统");
                for (auto& p:m.choices) push(p.label());
                SendMessageW(c,CB_SETCURSEL,m.selected+(m.choices.size()!=1?1:0),0);
                EnableWindow(c,!m.choices.empty());
                nextButton();
                if (!m.data.admin) display({Next,Help});
                else display({Select,Report,Rescan,Help,Next});
                break;
            }
            case Page::Confirm: {
                bool restoring=m.current() && m.current()->rebuild();
                bool creating=restoring && m.current()->create();
                SendMessageW(get(Fresh),BM_SETCHECK,m.fresh?BST_CHECKED:BST_UNCHECKED,0);
                SendMessageW(get(Accept),BM_SETCHECK,BST_UNCHECKED,0);
                SetWindowTextW(get(Start),restoring?L"继续核对分区":m.demo?L"模拟完成":L"确认并修复");
                SetWindowTextW(get(Accept),m.current() && m.current()->retiring()?
                    L"我已核对旧 ESP 路径和编号，另行备份了数据，确认删除此旧分区。":creating?
                    (m.current()->shrink()?L"我已在其他硬盘备份数据，同意缩小 Windows 分区 512 MB，并新建 EFI。":
                        L"我已在其他硬盘备份数据，确认此未分配范围可用于新建 EFI。"):
                    restoring?L"我已核对 EFI 范围并另行备份数据，确认可以清空该 EFI 分区的全部内容。":
                    L"我已核对目标，已备份重要数据。如使用 BitLocker，已准备好恢复密钥。");
                m.accepted=false;
                EnableWindow(get(Start),FALSE);
                if (restoring) display({Back,Accept,Start});
                else display({Back,Fresh,Accept,Start});
                break;
            }
            case Page::FinalCheck: {
                SetWindowTextW(get(PartitionEntry),L"");
                SetWindowTextW(get(Start),m.current() && m.current()->retiring()?
                    (m.demo?L"模拟删除旧 ESP":L"确认删除旧 ESP"):m.demo?L"模拟重建":
                    m.current() && m.current()->create()?(m.current()->shrink()?L"压缩并新建 EFI":L"备份并新建 EFI"):L"备份并格式化 ESP");
                EnableWindow(get(Start),FALSE);
                display({PartitionEntry,Back,Start});
                break;
            }
            case Page::Report:
                SetWindowTextW(get(200),m.report().c_str());
                display({Back,200,Copy,Save});
                break;
            case Page::Finish:
                if (m.result.next) {
                    SetWindowTextW(get(Follow),m.result.next->retiring()?L"核对删除旧 ESP":L"核对同盘新建 ESP");
                    SetWindowTextW(get(Exit),m.result.next->retiring()?L"保留旧 ESP 并退出":L"退出");
                    if (m.demo) display({Report,Rescan,Follow,Exit});
                    else display({Report,Follow,Exit});
                } else {
                    SetWindowTextW(get(Exit),L"退出");
                    display({Report,Rescan,Exit});
                }
                break;
            default: break;
            }
        }
        InvalidateRect(win,nullptr,FALSE);
    }
    void beginScan() {
        if (m.demo) {
            Scan sample=example();
            sample.firmware=L"UEFI"; sample.formatTool=true;
            Disk broken=damagedExample().disks.front();
            broken.number=3; broken.id=L"demo-3"; broken.model=L"NVMe SSD";
            broken.parts.back().letter=L"G:"; broken.parts.back().root=L"G:\\";
            sample.disks.insert(sample.disks.begin(),failedExample().disks.front());
            sample.disks.insert(sample.disks.begin(),broken);
            for (bool resize:{false,true}) {
                Disk extra=missingExample(resize).disks.front();
                extra.number=resize?5:4;
                extra.id=L"demo-"+to_wstring(extra.number);
                extra.model=resize?L"模拟压缩":L"模拟未分配空间";
                extra.parts.back().letter=resize?L"I:":L"H:";
                extra.parts.back().root=extra.parts.back().letter+L"\\";
                sample.disks.push_back(extra);
            }
            m.load(std::move(sample)); redraw(); return;
        }
        if (!elevated()) {
            Scan s; s.pe=inPE(); s.note=L"请点击右下角的按钮授予管理员权限，用于读取磁盘和分区信息。";
            m.load(s); redraw(); return;
        }
        m.stage=0; m.busy=true; m.page=Page::Work;
        m.data.pe=inPE(); redraw();
        std::thread([w=win]{
            auto out=std::make_unique<Scan>();
            try { *out=scan(); } catch (...) { out->note=L"读取磁盘信息时出错。请检查驱动和磁盘连接。"; }
            if (PostMessageW(w,SCANNED,0,(LPARAM)out.get())) out.release();
        }).detach();
    }
    bool hasPartitionConsent() const {
        wchar_t input[16]{};
        GetWindowTextW(get(PartitionEntry),input,16);
        auto p=m.current();
        return p && m.page==Page::FinalCheck && m.accepted && rebuildConsent(*p,input);
    }
    void finish(Result r) {
        if (m.followup) {
            r.includePrevious(m.result);
            if (!r.proof) r.proof=m.result.proof;
        }
        m.followup=false; m.accepted=false;
        m.result=std::move(r); m.busy=false;
        m.page=Page::Finish; redraw();
    }
    void simulate(const Plan& p) {
        Result r;
        r.ok=true;
        r.log=L"模拟完成，未执行任何修复命令。\r\n";
        if (p.retiring()) {
            r.removed=true;
            r.log+=L"模拟两次确认，删除旧 ESP  "+p.oldPath()+L"  保留新 ESP  "+p.targetPath()+L"\r\n";
        } else if (p.replacing()) {
            r.next=demoRetirement(p);
            r.next->title=L"新 ESP 引导已验证，可选择删除旧 ESP";
            r.log+=L"模拟压缩 Windows 512 MB，新建 ESP，格式化 FAT32，生成并检查引导。旧 ESP 暂时保留。\r\n";
        } else if (p.disk.id==L"demo-6" && p.action==Action::RebuildEsp) {
            r.ok=false;
            r.next=replacementCandidate(p,m.data,VDS_E_CANT_QUICK_FORMAT);
            r.log+=L"模拟原分区镜像校验通过，原位格式化失败  0x8004242A。未修改分区布局。\r\n";
        } else if (p.rebuild()) {
            r.log+=p.shrink()?L"记录分区布局，核对可压缩量，压缩 512 MB，新建 EFI。\r\n":
                p.create()?L"备份并比对未分配范围，新建 EFI。\r\n":L"备份并比对 EFI.img，复查原 EFI。\r\n";
            r.log+=L"核对目标标识，格式化 FAT32，生成 Windows 引导并验证。\r\n";
        }
        finish(std::move(r));
    }
    void beginRepair() {
        auto current=m.current();
        if (!current || !current->ready || !m.accepted || m.busy) return;
        if (current->rebuild() && m.page==Page::Confirm) {
            m.page=Page::FinalCheck; redraw(); return;
        }
        const bool confirmed=hasPartitionConsent();
        if (current->rebuild() ? !confirmed : m.page!=Page::Confirm) return;
        if (m.demo) { simulate(*current); return; }
        if (current->replacing() && (!m.followup || !m.result.proof)) return;
        if (!m.data.admin || !m.data.pe || !elevated() || !inPE()) return;
        m.page=Page::Work; m.busy=true; m.stage=1; redraw();
        std::thread([w=win,p=*current,fresh=m.fresh,confirmed,proof=m.result.proof] {
            auto out=std::make_unique<Result>();
            auto progress=[w](int i){ PostMessageW(w,PROGRESS,i,0); };
            if (p.retiring()) {
                RetireOps ops(proof);
                *out=retireEsp(p,confirmed,ops,progress);
            } else if (p.rebuild()) {
                RebuildOps ops(proof);
                *out=rebuildEsp(p,confirmed,ops,progress);
            } else {
                WindowsOps ops;
                *out=repair(p,fresh,ops,progress);
            }
            if (PostMessageW(w,FINISHED,0,(LPARAM)out.get())) out.release();
        }).detach();
    }
    void clipboard() {
        Str s=m.report();
        SIZE_T n=(s.size()+1)*sizeof(wchar_t);
        HGLOBAL block=GlobalAlloc(GMEM_MOVEABLE,n);
        void* data=block?GlobalLock(block):nullptr;
        bool copied=false;
        if (data) {
            memcpy(data,s.c_str(),n); GlobalUnlock(block);
            if (OpenClipboard(win)) {
                if (EmptyClipboard()) copied=SetClipboardData(CF_UNICODETEXT,block)!=nullptr;
                CloseClipboard();
            }
        }
        if (!copied && block) GlobalFree(block);
        notice(copied?L"报告已复制。发送前请核对内容。":L"剪贴板不可用，请保存报告。");
    }
    void action(int id,int event) {
        if (m.busy || !get(id) || !(GetWindowLongW(get(id),GWL_STYLE)&WS_VISIBLE) || !IsWindowEnabled(get(id))) return;
        if (id==PartitionEntry) {
            if (event==EN_CHANGE) EnableWindow(get(Start),hasPartitionConsent());
            return;
        }
        if (id==Select) {
            if (event==CBN_SELCHANGE) {
                m.selected=(int)SendMessageW(get(id),CB_GETCURSEL,0,0)-(m.choices.size()!=1?1:0);
                nextButton(); InvalidateRect(win,nullptr,FALSE);
            }
            return;
        }
        if (event!=BN_CLICKED) return;
        switch (id) {
        case Back:
            if (m.page==Page::Confirm && m.followup) {
                m.followup=false; m.page=Page::Finish;
            } else m.page=m.page==Page::Report?m.beforeReport:m.page==Page::FinalCheck?Page::Confirm:Page::Inspect;
            m.accepted=false; redraw(); break;
        case Report: m.beforeReport=m.page; m.page=Page::Report; redraw(); break;
        case Copy: clipboard(); break;
        case Save: {
            Str path=folder()+L"BootFix-Report-"+stamp()+L".txt";
            if (saveText(path,m.report())) notice(L"报告已保存到\r\n"+path);
            else notice(L"无法保存到程序目录。请复制报告，或将程序放在可写的 U 盘上。\r\n"+errorText(),MB_ICONWARNING);
            break;
        }
        case Help:
            notice(L"1. 将本程序复制到已制作好的 64 位 WinPE 救援 U 盘。从 U 盘启动后打开程序。\r\n\r\n"
                   L"2. 核对系统盘容量和编号。PE 中盘符可能变化。没有找到系统时，请检查存储驱动，或由机主自行解锁 BitLocker。\r\n\r\n"
                   L"3. 确认数据已备份，再核对写入位置。检测到坏盘、异响或频繁掉盘，请停止操作，优先保全数据。\r\n\r\n"
                   L"4. ESP 损坏时先备份镜像，再格式化原分区。若格式化失败且复核通过，可单独确认在同盘另建 ESP，必要时压缩 Windows 512 MB。新引导验证后可选择保留或删除旧 ESP。\r\n\r\n"
                   L"需要协助时，点击“查看报告”。请勿发送 BitLocker 恢复密钥。");
            break;
        case Follow:
            if (m.page==Page::Finish && m.result.next && m.result.next->ready &&
                m.result.next->replacing() && (m.demo || m.result.proof)) {
                m.followup=true;
                m.page=Page::Confirm; redraw();
            }
            break;
        case Rescan: beginScan(); break;
        case Next:
            if (!m.data.admin && !m.demo) {
                Str path=applicationPath();
                HMODULE lib=LoadLibraryExW(L"shell32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
                auto address=lib?GetProcAddress(lib,"ShellExecuteW"):nullptr;
                decltype(&ShellExecuteW) launch=nullptr;
                memcpy(&launch,&address,sizeof launch);
                bool ok=launch && !path.empty() && (INT_PTR)launch(win,L"runas",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL)>32;
                if (lib) FreeLibrary(lib);
                if (ok) DestroyWindow(win);
                else notice(L"未获得管理员权限。请右键选择“以管理员身份运行”。",MB_ICONWARNING);
            } else if (m.current() && m.current()->ready) {
                m.page=Page::Confirm; m.fresh=m.current()->dst.bcd==Check::Damaged; redraw();
            }
            break;
        case Fresh:
            m.fresh=SendMessageW(get(Fresh),BM_GETCHECK,0,0)==BST_CHECKED;
            m.accepted=false;
            SendMessageW(get(Accept),BM_SETCHECK,BST_UNCHECKED,0);
            EnableWindow(get(Start),FALSE); InvalidateRect(win,nullptr,FALSE); break;
        case Accept: m.accepted=SendMessageW(get(Accept),BM_GETCHECK,0,0)==BST_CHECKED;
            EnableWindow(get(Start),m.accepted); break;
        case Start: beginRepair(); break;
        case Exit: DestroyWindow(win); break;
        }
    }
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_CREATE: init(); return 0;
        case WM_QUERYENDSESSION:
            if (m.busy && m.stage) return FALSE;
            break;
        case WM_CLOSE:
            if (m.busy && m.stage) notice(L"正在处理引导文件，请等待完成。",MB_ICONWARNING);
            else DestroyWindow(win);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORBTN: case WM_CTLCOLORSTATIC: {
            auto dc=(HDC)wp;
            bool report=(HWND)lp==get(200);
            SetTextColor(dc,ink);
            SetBkColor(dc,report?white:paper);
            return (LRESULT)(report?(HBRUSH)GetStockObject(WHITE_BRUSH):background);
        }
        case WM_MEASUREITEM:
            if (wp==Select) { ((MEASUREITEMSTRUCT*)lp)->itemHeight=px(29); return TRUE; }
            break;
        case WM_DRAWITEM: {
            auto& b=*(DRAWITEMSTRUCT*)lp;
            if (wp==Select) {
                bool active=(b.itemState&ODS_SELECTED)!=0;
                auto color=CreateSolidBrush(active?softBlue:white);
                FillRect(b.hDC,&b.rcItem,color);
                DeleteObject(color);
                if (b.itemID!=(UINT)-1) {
                    LRESULT len=SendMessageW(b.hwndItem,CB_GETLBTEXTLEN,b.itemID,0);
                    if (len>=0) {
                        Str text((size_t)len+1,0);
                        SendMessageW(b.hwndItem,CB_GETLBTEXT,b.itemID,(LPARAM)text.data());
                        auto prev=SelectObject(b.hDC,regular);
                        SetTextColor(b.hDC,active?blue:ink);
                        SetBkMode(b.hDC,TRANSPARENT);
                        RECT rc=b.rcItem;
                        rc.left+=px(10); rc.right-=px(4);
                        DrawTextW(b.hDC,text.c_str(),-1,&rc,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                        SelectObject(b.hDC,prev);
                    }
                }
                return TRUE;
            }
            wchar_t caption[96]{};
            GetWindowTextW(b.hwndItem,caption,96);
            FillRect(b.hDC,&b.rcItem,background);
            int w=MulDiv(b.rcItem.right,96,dpi);
            Drawing{b.hDC,dpi}.button(caption,0,0,w,40,wp==Next||wp==Start||wp==Save||wp==Follow||wp==Exit,
                (b.itemState&ODS_DISABLED)!=0,(b.itemState&ODS_SELECTED)!=0,(b.itemState&ODS_FOCUS)!=0,
                wp==Start && m.page==Page::FinalCheck && !m.demo);
            return TRUE;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc=BeginPaint(win,&ps);
            HDC buf=CreateCompatibleDC(dc);
            HBITMAP bmp=CreateCompatibleBitmap(dc,px(width),px(height));
            auto old=SelectObject(buf,bmp);
            Drawing{buf,dpi}.paint(m);
            BitBlt(dc,0,0,px(width),px(height),buf,0,0,SRCCOPY);
            SelectObject(buf,old); DeleteObject(bmp); DeleteDC(buf);
            EndPaint(win,&ps); return 0;
        }
        case WM_COMMAND: action(LOWORD(wp),HIWORD(wp)); return 0;
        case SCANNED: {
            std::unique_ptr<Scan> out((Scan*)lp);
            m.load(std::move(*out)); redraw(); return 0;
        }
        case PROGRESS: m.stage=(int)wp; InvalidateRect(win,nullptr,FALSE); return 0;
        case FINISHED: {
            std::unique_ptr<Result> out((Result*)lp);
            finish(std::move(*out)); return 0;
        }
        }
        return DefWindowProcW(win,msg,wp,lp);
    }
};
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    App* a=(App*)GetWindowLongPtrW(h,GWLP_USERDATA);
    if (msg==WM_NCCREATE) {
        a=(App*)((CREATESTRUCTW*)lp)->lpCreateParams;
        a->win=h;
        SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)a);
    }
    if (!a) return DefWindowProcW(h,msg,wp,lp);
    try { return a->message(msg,wp,lp); }
    catch (...) {
        a->notice(L"无法完成操作，请检查 PE 环境和可用内存。",MB_ICONERROR);
        if (msg==WM_CREATE) return -1;
        return 0;
    }
}
}
#ifndef BOOTFIX_TEST
int WINAPI wWinMain(_In_ HINSTANCE instance,_In_opt_ HINSTANCE,_In_ LPWSTR args,_In_ int) {
    using namespace bf;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX);
    SetDllDirectoryW(L"");
    App a;
    a.m.demo=Str(args)==L"--demo";
    const wchar_t* lockName=a.m.demo?L"Local\\BootFix3Demo":elevated()?L"Local\\BootFix3":L"Local\\BootFix3Reader";
    Handle mutex(CreateMutexW(nullptr,FALSE,lockName));
    if (!mutex || GetLastError()==ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr,L"已有 BootFix 窗口或无法创建独占锁。请先检查现有窗口。",L"BootFix",MB_ICONINFORMATION); return 1;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc=proc; wc.hInstance=instance; wc.lpszClassName=L"BootFix3Window";
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1)); wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&wc)) return 1;
    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))
        work={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
    HDC desktop=GetDC(nullptr);
    a.dpi=std::clamp(GetDeviceCaps(desktop,LOGPIXELSX),96,288);
    ReleaseDC(nullptr,desktop);
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    RECT rect{};
    do {
        rect={0,0,a.px(width),a.px(height)};
        AdjustWindowRectEx(&rect,style,FALSE,0);
        if ((rect.right-rect.left<=work.right-work.left && rect.bottom-rect.top<=work.bottom-work.top) || a.dpi<=76) break;
        a.dpi-=2;
    } while (true);
    int w=rect.right-rect.left,h=rect.bottom-rect.top;
    if (!CreateWindowExW(0,wc.lpszClassName,L"BootFix  ·  Windows 引导修复",style,
        (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,&a)) return 1;
    ShowWindow(a.win,SW_SHOWNORMAL);
    a.beginScan();
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        if (msg.message==WM_KEYDOWN && msg.wParam==VK_ESCAPE && !a.m.busy &&
            (a.m.page==Page::Report || a.m.page==Page::Confirm || a.m.page==Page::FinalCheck)) {
            a.action(Back,BN_CLICKED); continue;
        }
        if (!IsDialogMessageW(a.win,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return 0;
}
#endif

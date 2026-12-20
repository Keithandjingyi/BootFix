#pragma once
#include "platform.h"
#include "examples.h"

namespace bf {
enum class Page { Inspect, Confirm, FinalCheck, Work, Finish, Report };
constexpr int width=754, height=538;
constexpr COLORREF blue=RGB(26,87,213), ink=RGB(22,40,69), gray=RGB(75,94,119),
    paper=RGB(245,248,253), white=RGB(255,255,255), edge=RGB(215,225,240),
    softBlue=RGB(232,240,255), green=RGB(0,105,79), amber=RGB(148,76,6), red=RGB(167,56,41);
inline const wchar_t* steps[]={L"检测磁盘和 Windows", L"重新核对磁盘",L"连接引导分区",
    L"备份并校验原文件",L"复查目标盘符",L"写入引导文件",L"验证默认启动项",
    L"备份并校验 EFI 原始镜像",L"复查目标并格式化 EFI 分区",L"核对新文件系统和分区标识",
    L"检查压缩条件并新建 EFI 分区",L"备份原范围并新建 EFI 分区",L"复核新引导和旧 ESP，按确认清理旧分区"};
struct Model {
    Scan data;
    std::vector<Plan> choices;
    int selected=-1, stage=0;
    bool demo=false, busy=false, fresh=false, accepted=false;
    Page page=Page::Inspect, beforeReport=Page::Inspect;
    Result result;
    bool followup=false;
    const Plan* current() const {
        if (followup && result.next) return &*result.next;
        return selected>=0 && selected<(int)choices.size() ? &choices[selected] : nullptr;
    }
    void load(Scan s) {
        data=std::move(s); choices=plans(data); selected=choices.size()==1 || demo ? 0 : -1;
        busy=fresh=accepted=followup=false;
        if (demo) for (auto& p:choices) {
            if (p.disk.id==L"demo-6") {
                p.scenario=L"ESP 格式化失败 · 同盘替换";
                p.advice=L"模拟原位格式化失败。接下来可演示压缩 Windows 512 MB、建立新 ESP、验证引导和单独删除旧 ESP。";
            } else if (p.action==Action::RebuildEsp) p.scenario=L"ESP 分区损坏 · RAW";
            else if (p.create()) p.scenario=p.shrink()?L"ESP 缺失 · 压缩新建":L"ESP 缺失 · 空闲空间新建";
            else if (!p.disk.efi()) p.scenario=L"BIOS · 启动模式不符";
            else if (!p.dst.number) p.scenario=L"分区布局不完整";
            else p.scenario=L"引导文件损坏 · BCD 缺失";
        }
        page=Page::Inspect; result={};
    }
    Str report() const {
        bool done=page==Page::Finish || (page==Page::Report && beforeReport==Page::Finish);
        Str text=done?L"操作前的检测记录\r\n":L"";
        text+=summary(data,current());
        if (done) {
            if (result.next) {
                auto& q=*result.next;
                text+=L"\r\n可选后续操作    "+q.title+L"\r\n旧 ESP    "+q.oldPath()+L"  "+q.oldEsp.id+
                    L"\r\n新 ESP    "+q.targetPath()+L"  "+q.dst.id+L"\r\n";
            }
            text+=L"\r\n操作结果    "+(demo?Str(L"模拟演示"):result.outcome())+L"\r\n"+result.error+L"\r\n"+result.cleanup+
                L"\r\n备份位置    "+(result.backup.empty()?L"无":result.backup)+L"\r\n"+result.log;
        }
        return text;
    }
};
struct Drawing {
    HDC dc;
    int dpi;
    int px(int x) const { return MulDiv(x,dpi,96); }
    RECT box(int x,int y,int w,int h) const { return {px(x),px(y),px(x+w),px(y+h)}; }
    HFONT font(int size,bool bold=false) const {
        return CreateFontW(-px(size),0,0,0,bold?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH|FF_SWISS,L"Microsoft YaHei UI");
    }
    void label(const Str& text, int x,int y,int w,int h,int size,COLORREF color,bool bold=false,
               UINT flags=DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS) const {
        RECT r=box(x,y,w,h);
        HFONT f=font(size,bold);
        auto prev=SelectObject(dc,f);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
        DrawTextW(dc,text.c_str(),(int)text.size(),&r,flags|DT_NOPREFIX);
        SelectObject(dc,prev); DeleteObject(f);
    }
    void panel(int x,int y,int w,int h,int radius,COLORREF fill,COLORREF outline) const {
        auto b=CreateSolidBrush(fill);
        auto pen=CreatePen(PS_SOLID,1,outline);
        auto oldB=SelectObject(dc,b), oldP=SelectObject(dc,pen);
        RoundRect(dc,px(x),px(y),px(x+w),px(y+h),px(radius*2),px(radius*2));
        SelectObject(dc,oldB); SelectObject(dc,oldP); DeleteObject(b); DeleteObject(pen);
    }
    void pill(const Str& s,int x,int y,int w,COLORREF bg,COLORREF fg) const {
        panel(x,y,w,28,14,bg,bg);
        label(s,x,y,w,28,13,fg,true,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    void row(int y, const Str& title,const Str& value,const Str& tag, COLORREF color=ink) const {
        label(title,48,y,132,41,14,gray);
        label(value,187,y,372,41,15,ink,true);
        label(tag,557,y,149,41,14,color,false,DT_SINGLELINE|DT_RIGHT|DT_VCENTER|DT_END_ELLIPSIS);
    }
    void banner(const Str& title,const Str& body,COLORREF fg,COLORREF bg,int top=344,int h=108) const {
        panel(28,top,698,h,12,bg,bg);
        label(title,48,top+10,657,30,17,fg,true);
        label(body,48,top+46,653,h-48,15,ink,false,DT_WORDBREAK|DT_EDITCONTROL|DT_END_ELLIPSIS);
    }
    void button(const Str& name,int x,int y,int w,int h,bool primary,bool disabled,bool pressed,bool focused=false,bool danger=false) const {
        COLORREF bg=disabled ? RGB(226,232,241) : primary ? (pressed?RGB(21,62,161):blue) : (pressed?softBlue:white);
        if (danger && !disabled) bg=pressed?RGB(137,39,28):red;
        panel(x,y,w,h,8,bg,focused?ink:primary?bg:edge);
        label(name,x,y,w,h,15,disabled?RGB(109,125,146):primary?white:ink,true,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        if (focused) { RECT rc=box(x+5,y+5,w-10,h-10); DrawFocusRect(dc,&rc); }
    }
    void paint(const Model& m) const {
        panel(0,0,width,height,0,paper,paper);
        panel(0,0,width,81,0,white,white);
        panel(0,80,width,1,0,edge,edge);
        HICON icon=(HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),IMAGE_ICON,px(48),px(48),LR_SHARED);
        if (icon) DrawIconEx(dc,px(26),px(16),icon,px(48),px(48),0,nullptr,DI_NORMAL);
        label(L"BootFix",87,10,112,36,25,ink,true);
        label(L"引导修复",198,14,120,30,18,ink,true);
        label(L"Windows  10 / 11     ·     x64     ·     "+Str(Version),88,44,360,24,13,gray);
        pill(m.demo ? L"演示模式  ·  模拟数据" : m.data.pe ? L"WinPE  ·  离线环境" : L"Windows  ·  只读检测",
            536,26,190,m.demo?RGB(255,242,214):softBlue,m.demo?amber:blue);
        auto p=m.current();
        if (m.busy) {
            int k=m.stage;
            label(steps[k],32,160,690,54,24,ink,true,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            panel(127,237,500,10,5,edge,edge);
            panel(127,237,k?500*(k>=10?2:k>6?k-5:k)/6:112,10,5,blue,blue);
            label(k ? L"请保持供电，等待操作完成。" : L"正在读取磁盘信息，耗时取决于磁盘状态。",
                  32,265,690,42,16,gray,false,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            if (k && p) label(p->label(),36,323,682,32,14,gray,false,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
            return;
        }
        switch (m.page) {
        case Page::Inspect: {
            if (!m.data.admin) {
                label(L"先检查磁盘与引导文件",30,110,680,42,23,ink,true);
                label(L"需要管理员权限读取磁盘分区。检测阶段不会改写引导。",31,155,685,32,16,gray);
                panel(28,206,698,138,12,white,edge);
                row(210,L"第一步",L"以管理员身份检查磁盘和分区",L"只读检测",blue);
                row(254,L"第二步",L"核对 Windows 所在磁盘，查看报告",L"可复制或保存",blue);
                row(298,L"第三步",L"从救援 U 盘进入 WinPE 后确认修复",L"先备份再写入",green);
                label(L"硬盘异响、频繁掉盘或读取卡顿时，请立即停止操作，优先保全数据。",31,374,690,39,15,amber,true);
                break;
            }
            label(m.demo?L"选择故障演示":L"选择要修复的 Windows",28,94,370,32,17,ink,true);
            label(m.demo?L"共 "+to_wstring(m.choices.size())+L" 个模拟案例":L"共找到 "+to_wstring(m.choices.size())+L" 个系统",499,94,227,32,14,gray,false,DT_SINGLELINE|DT_RIGHT|DT_VCENTER);
            panel(28,188,698,138,12,white,edge);
            panel(47,234,660,1,0,edge,edge);
            panel(47,278,660,1,0,edge,edge);
            if (p) {
                const Part& b=p->dst;
                row(192,L"系统磁盘",p->disk.name()+L"    "+sizeText(p->disk.bytes)+L"    "+p->disk.model,p->mode()+L" / "+p->disk.layout(),blue);
                if (p->create()) {
                    row(236,L"EFI 系统分区",L"未找到    ·    计划新建 "+sizeText(b.bytes),L"FAT32",amber);
                    row(280,L"空间来源",p->shrink()?L"缩小 Windows 分区 512 MB":L"使用同盘未分配空间",p->shrink()?L"更改卷大小":L"不压缩卷",p->shrink()?red:green);
                } else if (p->rebuild()) {
                    row(236,p->target(),b.name(),b.fileSystem(),red);
                    row(280,L"修复方式",L"备份镜像后原位重建 FAT32",L"清空原 ESP",red);
                } else {
                    row(236,p->target(),b.number?b.name()+L"    "+b.fileSystem():L"未确定",b.free?L"可用 "+sizeText(b.free):L"待检查",gray);
                    row(280,L"引导文件",L"启动管理器  "+checkText(b.manager),L"BCD  "+checkText(b.bcd),p->suspect?amber:gray);
                }
                banner(p->title,p->advice,p->ready&&!p->suspect?green:amber,p->ready&&!p->suspect?RGB(226,246,239):RGB(255,244,222));
            } else {
                row(192,L"当前固件",m.data.firmware,m.data.pe?L"WinPE":L"Windows");
                row(236,L"物理磁盘",to_wstring(m.data.disks.size())+L" 块",m.data.admin?L"管理员":L"普通权限");
                row(280,L"目标分区",L"等待确认",L"仅检测",blue);
                bool fault=std::any_of(m.data.disks.begin(),m.data.disks.end(),[](const Disk& d){return d.fault;});
                banner(fault?L"发现硬盘故障信号，已停止检测":m.choices.empty()?L"未找到可选系统":L"请选择需要修复的系统",
                    m.choices.empty()?m.data.note:L"发现多个 Windows。请按硬盘型号、容量和分区编号核对。无法判断时请打开检测报告并发给技术人员。",amber,RGB(255,244,222));
            }
            break;
        }
        case Page::Confirm:
            if (p) {
                if (p->retiring()) {
                    label(L"是否删除旧 ESP 分区？",28,95,550,40,20,ink,true);
                    pill(L"第 1 / 2 步",596,102,130,RGB(255,236,232),red);
                    panel(28,146,698,138,12,white,edge);
                    row(149,L"将删除旧 ESP",p->disk.name()+L"  /  "+p->oldEsp.name(),p->oldEsp.fileSystem(),red);
                    row(193,L"保留新 ESP",p->disk.name()+L"  /  "+p->dst.name(),L"引导已验证",green);
                    row(237,L"保留 Windows",p->source(),p->src.name(),green);
                    label(p->oldPath(),31,298,690,31,16,ink,true);
                    label(L"删除会释放旧分区空间，不能撤销。只恢复了 Windows 引导，仍需重启验证。",31,335,690,28,15,red,true);
                    label(L"选择“返回”可保留旧 ESP。请核对多系统、厂商引导与独立备份。",31,365,690,28,15,ink);
                    break;
                }
                if (p->create()) {
                    label(p->replacing()?L"在同一块硬盘上另建 ESP":L"核对新建 EFI 方案",28,95,600,40,20,ink,true);
                    pill(L"第 1 / 2 步",596,102,130,softBlue,blue);
                    panel(28,146,698,138,12,white,edge);
                    row(149,L"Windows 来源",p->source()+L"    "+p->src.name(),p->disk.name());
                    row(193,L"空间来源",p->shrink()?L"将 Windows 分区缩小 512 MB":L"使用已有未分配空间",p->shrink()?L"更改卷大小":L"不压缩卷",p->shrink()?red:green);
                    row(237,L"新建分区",L"EFI    ·    "+sizeText(p->dst.bytes)+L"    ·    FAT32",L"仅此磁盘",blue);
                    label(p->shrink()?L"将调整 Windows 分区。加密、卷状态异常或实际可压缩量不足时自动停止。":
                        L"创建分区将覆盖拟用空间。如果该处曾有数据需要恢复，请返回。",31,299,690,30,15,red,true);
                    label(p->shrink()?L"压缩前会保存布局记录，不能恢复个人文件。请先做独立备份。":
                        L"先保存原布局和拟用空间的镜像，再新建 EFI。镜像保存在 Windows 盘。",31,334,690,28,15,ink);
                    label(p->replacing()?L"旧 ESP 暂时保留。新引导验证通过后，需另行确认是否删除旧分区。":
                        L"请确认已备份重要数据。不要在多系统或硬盘异常时继续。",31,364,690,28,15,ink);
                    break;
                }
                if (p->rebuild()) {
                    label(L"核对 ESP 原位重建",28,95,620,40,20,ink,true);
                    pill(L"第 1 / 2 步",596,102,130,softBlue,blue);
                    panel(28,146,698,138,12,white,edge);
                    row(149,L"Windows 来源",p->source(),p->disk.name());
                    row(193,L"将格式化",p->disk.name()+L"  /  "+p->dst.name(),p->dst.fileSystem()+L" → FAT32",red);
                    row(237,L"先备份镜像",p->src.root+L"BootFix-Backup-日期时间",L"逐字节校验",green);
                    label(L"原 ESP 的所有文件将被清空。只恢复 Windows 引导，原分区大小不变。",31,299,690,30,15,red,true);
                    label(p->targetPath(),31,334,690,28,15,ink,true);
                    label(L"多系统、厂商恢复引导或硬盘异常时，请停止。使用 BitLocker 请准备恢复密钥。",31,364,690,28,15,ink);
                    break;
                }
                label(L"核对本次写入位置",28,95,680,40,20,ink,true);
                panel(28,146,698,138,12,white,edge);
                row(149,L"文件来源",p->source(),p->disk.name());
                row(193,L"写入位置",p->disk.name()+L"  /  "+p->dst.name(),p->mode()+L"    "+p->dst.fs,blue);
                row(237,L"原文件备份",p->src.root+L"BootFix-Backup-日期时间",L"自动校验",green);
                label(L"将更新 Windows 引导文件和启动菜单。多系统、定制引导或硬盘异响时请返回。",31,295,698,32,15,ink);
                label(m.fresh?L"全新配置可能丢失原有多系统菜单和自定义设置。":L"默认使用系统工具迁移原有配置，BCD 损坏时可选择重新生成。",
                    50,364,675,28,14,m.fresh?red:gray);
                if (m.demo) label(L"演示模式仅模拟结果",285,476,234,40,14,amber,true);
            }
            break;
        case Page::FinalCheck:
            if (p) {
                if (p->retiring()) {
                    label(L"再次确认删除旧 ESP",28,95,550,40,20,ink,true);
                    pill(L"第 2 / 2 步",596,102,130,RGB(255,236,232),red);
                    panel(28,145,698,105,12,white,edge);
                    label(p->disk.name()+L"  /  "+p->oldEsp.name()+L"    "+p->disk.model+L"  "+sizeText(p->disk.bytes),48,155,657,36,16,red,true);
                    label(p->oldPath(),48,197,657,32,15,ink);
                    banner(L"只删除上面的旧 ESP，保留新分区 "+to_wstring(p->dst.number),
                        L"旧分区 ID  "+p->oldEsp.id+L"\r\n确认后会移除旧分区表项，释放的空间不会自动并回 Windows。",red,RGB(255,236,232),265,107);
                    label(L"输入要删除的旧 ESP 分区编号 "+to_wstring(p->oldEsp.number),30,392,420,40,16,ink,true);
                    panel(452,392,122,40,5,white,blue);
                    if (m.demo) label(L"模拟演示，不会操作磁盘",225,476,295,40,14,amber,true);
                    break;
                }
                label(p->create()?L"再次确认新建 EFI 的磁盘":L"再次确认将清空的 ESP 分区",28,95,550,40,20,ink,true);
                pill(L"第 2 / 2 步",596,102,130,RGB(255,236,232),red);
                panel(28,145,698,105,12,white,edge);
                label(p->location(),48,155,657,36,16,ink,true);
                label(p->targetPath(),48,197,657,32,15,gray);
                if (p->create()) {
                    banner(p->shrink()?L"将缩小 "+p->src.letter+L" 卷 512 MB 并新建 EFI":L"将占用未分配空间并新建 EFI",
                        L"仅格式化核对过的新分区。失败后不会自动回滚分区表，请保持供电并保存报告。",red,RGB(255,236,232),265,107);
                    label(L"确认无误后，输入磁盘编号 "+to_wstring(p->disk.number),30,392,420,40,16,ink,true);
                } else {
                    banner(L"格式化会清空上面这个分区的全部内容",
                        L"先校验 EFI.img 镜像，再格式化并生成新引导。失败时不会自动回滚，请保持供电。",red,RGB(255,236,232),265,107);
                    label(L"确认无误后，输入 ESP 分区编号 "+to_wstring(p->dst.number),30,392,420,40,16,ink,true);
                }
                panel(452,392,122,40,5,white,blue);
                if (m.demo) label(L"模拟演示，不会操作磁盘",225,476,295,40,14,amber,true);
            }
            break;
        case Page::Finish: {
            const auto& r=m.result;
            const bool ok=r.ok;
            if (r.next) {
                const Plan& next=*r.next;
                bool retire=next.retiring();
                label(retire?L"新 ESP 引导检查通过，旧 ESP 仍保留":L"ESP 原位格式化失败",28,104,698,42,22,retire?green:amber,true);
                panel(28,161,698,97,12,white,edge);
                row(164,L"原 ESP",next.disk.name()+L"  /  "+next.oldEsp.name(),L"已备份镜像",green);
                row(208,retire?L"新 ESP":L"另建 ESP",retire?next.dst.name()+L"    FAT32":
                    next.shrink()?L"从 Windows 分区压缩 512 MB":L"使用未分配空间 "+sizeText(next.dst.bytes),
                    retire?L"已验证":L"尚未执行",retire?green:amber);
                banner(retire?L"可以保留旧 ESP，或单独确认删除":L"可以在同一块硬盘上另建 ESP",
                    retire?L"保留两个 ESP 时，固件可能仍指向旧分区。请保存报告，重启后核对实际启动项。删除旧 ESP 需要另外确认两次。":
                    L"核对新建方案后才会调整分区。新引导检查通过前，旧 ESP 会一直保留。请确保重要资料已在其他硬盘备份。",
                    amber,RGB(255,244,222),272,112);
                label(m.demo?L"演示模式仅模拟操作，未读写本机磁盘。":L"备份目录  "+r.backup,31,399,690,35,15,gray);
                break;
            }
            label(m.demo?L"演示结束，未写入磁盘":ok?r.removed?L"旧 ESP 已删除，新引导检查通过":(p && p->rebuild()?L"EFI 已重建，引导文件检查通过":L"引导文件已写入并通过检查"):L"操作未完成，请查看报告",
                  28,109,698,44,23,ok?green:red,true);
            banner(ok?L"下一步":r.outcome(),
                m.demo?(r.removed?L"已模拟从 Windows 分区压缩 512 MB，创建并验证新 ESP，最后删除旧 ESP。":L"演示使用模拟磁盘。退出后直接启动程序，即可检测真实环境。"):
                ok?(p && p->disk.efi()?L"关机并拔出救援 U 盘，再开机测试。若未启动，在固件里核对 Windows Boot Manager，必要时指定 EFI\\Microsoft\\Boot\\bootmgfw.efi。":
                    L"关机并拔出救援 U 盘，使用传统 BIOS 模式启动目标硬盘。若仍然失败，需另行检查 MBR 和分区引导扇区。"):
                r.error+L" "+r.cleanup,ok?green:red,ok?RGB(227,247,240):RGB(255,236,232),176,140);
            label(L"备份目录",30,342,150,26,14,gray);
            label(r.backup.empty()?L"无":r.backup,30,371,690,32,16,ink,true);
            label(L"如需远程帮助，请在退出前保存报告。",30,410,690,32,15,gray);
            break;
        }
        case Page::Report:
            label(L"检测报告",28,94,228,36,19,ink,true);
            label(L"保存到程序所在目录，发送前请核对内容。",300,94,426,36,14,gray,false,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
            break;
        default: break;
        }
    }
};
}

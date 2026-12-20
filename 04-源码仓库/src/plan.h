#pragma once
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bf {
using Str = std::wstring;
using U64 = uint64_t;
using std::to_wstring;
constexpr U64 MB = 1024 * 1024;
constexpr U64 GB = 1024 * MB;
constexpr U64 ImageReserve = 128 * MB;
constexpr U64 ManifestReserve = MB;
constexpr U64 MaxEspImage = 2 * GB;
inline constexpr wchar_t Version[] = L"3.2";
inline constexpr wchar_t EspType[] = L"C12A7328-F81F-11D2-BA4B-00A0C93EC93B";
inline constexpr wchar_t DataType[] = L"EBD0A0A2-B9E5-4433-87C0-68B6B72699C7";
inline constexpr wchar_t ReservedType[] = L"E3C9E316-0B5C-4DB8-817D-F92DF00215AE";
inline constexpr wchar_t RecoveryType[] = L"DE94BBA4-06D1-4D40-A16A-BFD50179D6AC";
constexpr U64 NewEspBytes=512*MB;
inline Str sizeText(U64 n) {
    if (n < GB) return to_wstring(n / MB) + L" MB";
    return to_wstring(n / GB) + L"." + to_wstring(n % GB * 10 / GB) + L" GB";
}
inline Str upper(Str s) {
    for (auto& c : s) c = (wchar_t)towupper(c);
    return s;
}
enum class Style { Unknown, GPT, MBR };
enum class Check { Unknown, Missing, Damaged, Present, Unreadable };
enum class EspVolume { Unknown, Raw, Corrupt };
enum class Action { Files, RebuildEsp, CreateEsp, ShrinkCreateEsp, RetireEsp };
inline Str espVolumeText(EspVolume state) {
    if (state == EspVolume::Raw) return L"RAW";
    if (state == EspVolume::Corrupt) return L"文件系统损坏";
    return L"";
}
inline Str checkText(Check c) {
    switch (c) {
    case Check::Missing: return L"缺失";
    case Check::Damaged: return L"格式异常";
    case Check::Present: return L"初检正常";
    case Check::Unreadable: return L"读取失败";
    default: return L"未检查";
    }
}
struct Part {
    unsigned number = 0;
    U64 offset = 0, bytes = 0, free = 0, attributes = 0;
    Str id, type, letter, root, fs, issue;
    bool data = false, esp = false, active = false, primary = false;
    bool os = false, sourceOK = false, mapped = false, readOnly = false;
    EspVolume espVolume = EspVolume::Unknown;
    Check manager = Check::Unknown, bcd = Check::Unknown;
    Str name() const {
        return L"分区 " + to_wstring(number) + (letter.empty() ? L"" : L"  " + letter) +
               L"  ·  " + sizeText(bytes);
    }
    Str fileSystem() const { return espVolume == EspVolume::Unknown ? fs : espVolumeText(espVolume); }
};
struct Disk {
    unsigned number = 0;
    U64 bytes = 0, usableStart = 0, usableEnd = 0;
    unsigned sector = 0, maxPartitions = 0;
    Style style = Style::Unknown;
    Str id, model, issue, health = L"无预测数据";
    bool internal = false, writable = false, fault = false;
    std::vector<Part> parts;
    Str name() const { return L"磁盘 " + to_wstring(number); }
    Str layout() const { return style == Style::GPT ? L"GPT" : style == Style::MBR ? L"MBR" : L"未知"; }
    bool efi() const { return style == Style::GPT; }
    bool boot(const Part& p) const {
        return efi() ? p.esp : (style == Style::MBR && p.active && p.primary);
    }
};
struct Scan {
    bool pe = false, admin = false, tools = false, formatTool = false;
    Str firmware = L"未知", note;
    std::vector<Disk> disks;
};
struct Plan {
    Disk disk;
    Part src, dst, oldEsp;
    Str scenario;
    bool replacing() const { return !oldEsp.id.empty(); }
    bool retiring() const { return action==Action::RetireEsp; }
    Str oldPath() const {
        return L"\\\\?\\GLOBALROOT\\Device\\Harddisk"+to_wstring(disk.number)+L"\\Partition"+to_wstring(oldEsp.number);
    }
    Str title, advice;
    Action action = Action::Files;
    bool ready = false, suspect = false;
    bool rebuild() const { return action != Action::Files; }
    bool create() const { return action==Action::CreateEsp || action==Action::ShrinkCreateEsp; }
    bool shrink() const { return action==Action::ShrinkCreateEsp; }
    Str mode() const { return disk.efi() ? L"UEFI" : L"BIOS"; }
    Str source() const { return src.letter + L"\\Windows"; }
    Str target() const { return disk.efi() ? L"EFI 系统分区" : L"活动主分区"; }
    Str targetPath() const {
        if (create()) return L"\\\\.\\PhysicalDrive"+to_wstring(disk.number)+L"    ·    起始偏移 "+to_wstring(dst.offset/MB)+L" MB";
        return L"\\\\?\\GLOBALROOT\\Device\\Harddisk"+to_wstring(disk.number)+L"\\Partition"+to_wstring(dst.number);
    }
    Str location() const {
        if (create()) return disk.name()+L"  ·  新建 EFI "+sizeText(dst.bytes)+L"    "+disk.model+L"  "+sizeText(disk.bytes);
        return disk.name()+L" / "+dst.name()+L"    "+disk.model+L"  "+sizeText(disk.bytes);
    }
    Str label() const {
        if (!scenario.empty()) return L"【"+scenario+L"】 "+source()+L"   ·   "+disk.name()+
            L" / 分区 "+to_wstring(src.number)+L"   ·   "+sizeText(src.bytes)+L"   "+disk.model;
        return (src.letter.empty() ? Str(L"无盘符") : source()) + L"    ·    " + disk.name() +
            L" / 分区 " + to_wstring(src.number) + L"    ·    " + sizeText(src.bytes) +
            L"    ·    " + disk.layout() + L"    " + disk.model;
    }
};
inline bool samePartition(const Part& a, const Part& b) {
    return a.number == b.number && a.offset == b.offset && a.bytes == b.bytes &&
        a.id == b.id && a.type == b.type && a.attributes == b.attributes && a.readOnly == b.readOnly &&
        a.letter == b.letter && a.root == b.root && a.fs == b.fs && a.espVolume == b.espVolume;
}
// Only this session's original failed ESP can be set aside. It still
// occupies its entire physical range and counts against the GPT entry limit.
inline bool matchesOldEsp(const Part& a,const Part& old) {
    return !old.id.empty() && old.number && old.bytes && old.offset && old.type==EspType &&
        old.esp && old.mapped && !old.root.empty() && !old.os && !old.data && !old.readOnly &&
        old.espVolume!=EspVolume::Unknown && a.esp && a.mapped && !a.os && !a.data &&
        a.manager==old.manager && a.bcd==old.bcd && samePartition(a,old);
}
inline bool hasOldEsp(const Disk& d,const Part& old) {
    int found=0;
    for (auto& a:d.parts) {
        if (a.id!=old.id && a.number!=old.number && a.offset!=old.offset) continue;
        if (!matchesOldEsp(a,old)) return false;
        ++found;
    }
    return found==1;
}
// Only GPT usable ranges count as free space. Never count space inside a
// filesystem as unallocated, or allow overlapping, hidden or unknown layouts.
inline bool planNewEsp(const Disk& d,const Part& w,Part& target,bool& shrink,const Part* old=nullptr) {
    target={}; shrink=false;
    if (!d.efi() || !d.internal || !d.writable || d.fault || d.id.empty() || !d.issue.empty() ||
        d.parts.size()>=d.maxPartitions || !d.usableStart || d.usableStart>=d.usableEnd ||
        d.usableEnd>d.bytes || d.bytes>INT64_MAX || (d.sector!=512 && d.sector!=4096) ||
        !w.sourceOK || w.fs!=L"NTFS" || w.id.empty() || !w.data || w.type!=DataType || !w.os || w.readOnly)
        return false;
    if (old && !hasOldEsp(d,*old)) return false;
    std::vector<const Part*> parts;
    int systems=0;
    for (auto& a:d.parts) {
        const bool reserved=old && matchesOldEsp(a,*old);
        if ((a.esp && !reserved) || !a.bytes || !a.number || a.id.empty() || a.offset<d.usableStart ||
            a.offset>=d.usableEnd || a.bytes>d.usableEnd-a.offset || a.bytes%d.sector || a.offset%d.sector ||
            (!reserved && a.type!=DataType && a.type!=ReservedType && a.type!=RecoveryType)) return false;
        if (a.type==DataType && (!a.mapped || !a.issue.empty() || a.fs!=L"NTFS")) return false;
        for (auto b:parts) if (b->id==a.id || b->number==a.number) return false;
        if (a.os) {
            if (w.id!=a.id || w.number!=a.number || w.offset!=a.offset || w.bytes!=a.bytes) return false;
            ++systems;
        }
        parts.push_back(&a);
    }
    if (systems!=1) return false;
    std::sort(parts.begin(),parts.end(),[](const Part* a,const Part* b){return a->offset<b->offset;});
    U64 last=d.usableStart;
    auto gap=[&](U64 until) {
        U64 begin=((last+MB-1)/MB)*MB;
        if (begin>=until) return;
        U64 length=std::min(NewEspBytes,(until-begin)/MB*MB);
        if (length>=260*MB && length>target.bytes) { target.offset=begin; target.bytes=length; }
    };
    for (auto a:parts) {
        if (a->offset<last) return false;
        gap(a->offset);
        last=a->offset+a->bytes;
    }
    gap(d.usableEnd);
    if (!target.bytes) {
        if (w.bytes<=NewEspBytes || (w.offset+w.bytes)%MB || w.free<NewEspBytes+ImageReserve) return false;
        target.offset=w.offset+w.bytes-NewEspBytes;
        target.bytes=NewEspBytes;
        shrink=true;
    }
    target.type=EspType; target.esp=true;
    return true;
}
inline Plan inspect(const Scan& s, const Disk& d, const Part& w, bool prepared=false,const Part* old=nullptr) {
    Plan p;
    p.disk = d;
    p.src = w;
    auto stop = [&](Str title, Str advice) {
        p.title = title;
        p.advice = advice;
        return p;
    };
    if (old) {
        if (!d.efi() || !s.pe || !s.admin || !s.tools || !s.formatTool || s.firmware!=L"UEFI" ||
            !hasOldEsp(d,*old)) return stop(L"旧 ESP 状态已变化",L"请保存报告，核对分区布局。");
        p.oldEsp=*old;
    }
    int targets = 0, systems = 0;
    for (const auto& b : d.parts) {
        if (old && matchesOldEsp(b,*old)) continue;
        if (d.boot(b)) { ++targets; p.dst = b; }
        if (b.os) ++systems;
    }
    if (targets != 1) p.dst = {};
    const auto& b = p.dst;
    if (d.fault)
        return stop(L"磁盘有故障信号，停止写入", L"请关机并优先保全数据。检查硬盘及其连接，确认硬盘损坏后请更换。");
    for (const Disk& other : s.disks) if (other.fault)
        return stop(other.name()+L" 报告磁盘异常",L"请先关机并保全故障盘数据，隔离故障盘后再重新检测。");
    if (!d.issue.empty() || d.style == Style::Unknown || d.id.empty())
        return stop(L"无法确认磁盘信息", d.issue.empty() ? L"请检查分区表或加载存储驱动。" : d.issue);
    if (!d.internal) return stop(L"外接或未知设备，仅供检查", L"请核对是否选中了救援 U 盘。仅支持已识别的内置磁盘。");
    if (!d.writable || w.readOnly || b.readOnly)
        return stop(L"磁盘或分区不可写", L"先检查写保护、控制器和硬盘状态。不要强行取消只读。");
    if (w.letter.size()!=2 || w.letter[0]<L'A' || w.letter[0]>L'Z' || w.letter[1]!=L':' ||
        w.root!=w.letter+L"\\" || !w.mapped || !w.data || w.fs != L"NTFS" || !w.issue.empty())
        return stop(L"无法确认 Windows 卷", L"请在 PE 内检查盘符、NTFS 状态及 BitLocker 解锁情况，再重新检测。");
    if (!w.sourceOK)
        return stop(L"Windows 修复源不完整", L"缺少系统文件、引导模板或 x64 加载程序。请检查系统分区，必要时用匹配的安装介质修复系统。");
    if (systems != 1)
        return stop(L"同一磁盘有多个 Windows", L"自动写入可能改变其他系统的启动项。请保存报告，核对多系统配置。");
    if (!targets && d.efi()) {
        bool shrink=false;
        if (!planNewEsp(d,w,p.dst,shrink,old))
            return stop(L"EFI 分区缺失，暂不能新建",L"请检查分区布局、解锁状态和剩余空间，保存报告后人工核对。");
        p.action=shrink?Action::ShrinkCreateEsp:Action::CreateEsp;
        p.suspect=true;
        if (!s.pe || !s.admin || s.firmware!=L"UEFI" || !s.tools || !s.formatTool)
            return stop(L"EFI 分区缺失，当前仅检测",L"请通过 UEFI 启动含 VDS、BCDBoot 和 BCDEdit 的 64 位 WinPE 再检测。");
        if (w.free<(prepared?0:p.dst.bytes+ManifestReserve)+ImageReserve)
            return stop(L"备份空间不足",L"Windows 盘可用空间不足，请检查数据备份和磁盘空间。");
        p.ready=true;
        if (old) return stop(L"ESP 格式化失败，可在同盘另建 ESP",shrink?
            L"需从 Windows 分区压缩 512 MB。先验证新引导，再单独确认是否删除旧 ESP。":
            L"可用同盘未分配空间。先验证新引导，再单独确认是否删除旧 ESP。");
        return stop(L"EFI 分区缺失，可在此盘新建",shrink?
            L"暂无合适的未分配空间。需先检查可压缩容量，确认后将 Windows 分区缩小 512 MB。":
            L"利用现有未分配空间新建 "+sizeText(p.dst.bytes)+L" EFI 分区。保留 Windows 分区大小，先备份拟用范围。");
    }
    if (!targets)
        return stop(d.efi() ? L"系统盘上找不到 EFI 分区" : L"系统盘上找不到活动主分区",
            L"检查原引导盘是否掉线或损坏。先备份数据，再由技术人员恢复分区。程序不会借用其他盘或自动分区。");
    if (targets != 1)
        return stop(L"存在多个候选引导分区", L"无法唯一确定写入位置。请保存报告并核对引导分区。");
    if (d.efi() && b.espVolume != EspVolume::Unknown) {
        p.action = Action::RebuildEsp;
        p.suspect = true;
        if (!old) p.scenario=b.espVolume==EspVolume::Raw?L"ESP 分区损坏 · RAW":L"ESP 分区损坏 · 文件系统异常";
        if (!b.mapped || b.root.empty() || b.id.empty() || b.id == w.id || w.id.empty() || !b.number ||
            !b.offset || b.number == w.number || b.os || b.data || b.type!=EspType || w.type!=DataType ||
            (!b.fs.empty() && b.fs!=L"RAW" && b.fs!=L"FAT32") ||
            b.offset>=d.bytes || b.bytes>d.bytes-b.offset ||
            b.bytes < (d.sector == 4096 ? 260 : 100) * MB || b.bytes > MaxEspImage ||
            (d.sector != 512 && d.sector != 4096) || b.offset % d.sector || b.bytes % d.sector)
            return stop(L"无法安全重建 EFI 分区",L"请先核对 EFI 的挂载状态、容量和分区标识，再考虑人工修复。");
        if (w.free < (prepared?0:b.bytes+ManifestReserve) + ImageReserve)
            return stop(L"EFI 镜像备份空间不足",L"Windows 分区需要至少 "+to_wstring((b.bytes+ImageReserve+ManifestReserve+MB-1)/MB)+L" MB 可用空间，才能完整备份并重建。");
        if (!s.pe || !s.admin)
            return stop(L"EFI 分区损坏，当前仅检测",L"用 UEFI 模式启动 64 位 WinPE，然后重新检测。");
        if (s.firmware != L"UEFI")
            return stop(L"重建需要 UEFI 启动的 WinPE",L"请从开机启动菜单选择带 UEFI 标记的救援 U 盘。");
        if (!s.tools || !s.formatTool)
            return stop(L"PE 缺少重建所需组件",L"请换用包含虚拟磁盘服务（VDS）、BCDBoot 和 BCDEdit 的 64 位 WinPE。");
        for (auto& other:d.parts) {
            if (other.number==w.number || other.number==b.number || (old && matchesOldEsp(other,*old))) continue;
            if ((other.type!=ReservedType && other.type!=RecoveryType && other.type!=DataType) ||
                (other.data && (!other.mapped || other.fs!=L"NTFS" || !other.issue.empty())))
                return stop(L"检测到未识别的同盘分区",L"可能存在其他系统或未解锁的数据卷。请先解锁并核对分区用途。");
        }
        p.ready = true;
        return stop(L"ESP 分区损坏，可以原位重建", L"先备份原始镜像，再将 ESP 格式化为 FAT32，重写 Windows 引导。若格式化失败，检查能否在同盘另建 ESP。");
    }
    if (!b.mapped || !b.issue.empty() || (d.efi() ? b.fs != L"FAT32" : (!b.data || b.fs != L"NTFS")))
        return stop(L"引导分区不可用", L"分区无法访问或文件系统不匹配。请先备份数据，排查文件系统或硬盘故障。");
    if (b.manager == Check::Unreadable || b.bcd == Check::Unreadable ||
        b.manager == Check::Unknown || b.bcd == Check::Unknown)
        return stop(L"无法安全读取引导文件", L"先排查介质损坏、目录异常或访问限制，避免继续写入。");
    if (b.free < 32 * MB || w.free < 128 * MB)
        return stop(L"剩余空间不足", L"引导分区至少需预留 32 MB，Windows 分区至少需预留 128 MB 供备份。请先核查占用。");
    p.suspect = b.manager != Check::Present || b.bcd != Check::Present;
    if (!s.pe || !s.admin)
        return stop(p.suspect ? L"发现引导异常，当前仅检测" : L"当前系统仅支持检测",
            L"从 64 位 WinPE 救援 U 盘启动，再运行本程序。仅在 PE 管理员环境中开放修复。");
    if (!s.tools)
        return stop(L"PE 缺少系统工具", L"请换用带 BCDBoot 和 BCDEdit 的新版 64 位 Windows PE。");
    if (s.firmware!=L"未知" && s.firmware!=p.mode())
        return stop(L"启动模式与目标磁盘不符",L"当前 PE 使用 "+s.firmware+L" 启动。请核对固件设置并以 "+p.mode()+L" 模式启动救援 U 盘。");
    p.ready = true;
    return stop(p.suspect ? L"发现引导文件异常" : L"关键文件通过初检",
        p.suspect ? L"可用此 Windows 恢复引导。请核对磁盘编号、备份数据，并准备好 BitLocker 恢复密钥。"
                  : L"初检只检查文件和文件头。若仍无法启动，请先核对固件启动顺序。确认需要刷新引导时可继续。");
}
inline std::vector<Plan> plans(const Scan& s, bool prepared=false,const Plan* session=nullptr) {
    std::vector<Plan> out;
    for (auto& d : s.disks) for (auto& p : d.parts)
        if (p.os) {
            if (session && session->replacing()) {
                if (d.number!=session->disk.number || d.id!=session->disk.id || p.id!=session->src.id) continue;
                out.push_back(inspect(s,d,p,prepared,&session->oldEsp));
            } else out.push_back(inspect(s,d,p,prepared));
        }
    return out;
}
inline bool samePlan(const Plan& a, const Plan& b) {
    return a.ready && b.ready && a.action == b.action && a.disk.number == b.disk.number && a.disk.id == b.disk.id &&
        a.disk.bytes == b.disk.bytes && a.disk.style == b.disk.style && a.disk.model == b.disk.model &&
        a.disk.sector == b.disk.sector &&
        samePartition(a.src,b.src) && samePartition(a.dst,b.dst) && samePartition(a.oldEsp,b.oldEsp) &&
        a.dst.manager == b.dst.manager && a.dst.bcd == b.dst.bcd;
}
inline bool rebuildConsent(const Plan& plan, const Str& entry) {
    if (plan.retiring()) return plan.ready && plan.replacing() && plan.oldEsp.number &&
        plan.oldEsp.number!=plan.dst.number && entry==to_wstring(plan.oldEsp.number);
    return plan.ready && plan.rebuild() && entry == to_wstring(plan.create()?plan.disk.number:plan.dst.number);
}
inline Str bootDir(bool efi) { return efi ? L"EFI\\Microsoft\\Boot" : L"Boot"; }
inline Str managerFile(bool efi) { return efi ? L"EFI\\Microsoft\\Boot\\bootmgfw.efi" : L"bootmgr"; }
inline Str command(const Plan& p, const Str& drive, bool fresh) {
    return L"bcdboot.exe " + p.source() + L" /s " + drive + L" /f " + p.mode() + (fresh ? L" /c" : L"");
}
inline Str summary(const Scan& s, const Plan* p) {
    Str r = L"BootFix " + Str(Version) + L" x64    " + (s.pe ? L"WinPE" : L"Windows") +
        L"    固件 " + s.firmware + (s.admin ? L"    管理员" : L"    普通权限") + L"\r\n";
    if (!s.note.empty()) r += s.note + L"\r\n";
    if (p) {
        r += L"\r\n" + p->label() + L"\r\n" + p->title + L"\r\n" + p->advice + L"\r\n";
        if (p->dst.number) r += L"引导目标  " + p->disk.name() + L" / " + p->dst.name() + L"  " + p->mode() + L"\r\n";
        if (p->create()) r += L"操作  新建 EFI  ·  "+sizeText(p->dst.bytes)+L"  ·  "+
            (p->shrink()?L"从 Windows 压缩 512 MB":L"使用未分配空间")+L"\r\n目标位置  "+p->targetPath()+L"\r\n";
        else if (p->rebuild()) r += L"操作  EFI 原位重建  ·  "+p->dst.fileSystem()+L" → FAT32\r\n目标路径  "+
            p->targetPath()+L"\r\nEFI 分区 ID  "+p->dst.id+L"\r\n";
    }
    r += L"\r\n磁盘与分区\r\n";
    for (auto& d : s.disks) {
        r += d.name() + L"   " + d.model + L"   " + sizeText(d.bytes) + L"   " + d.layout() +
             (d.internal ? L"   内置" : L"   外接或未知") + (d.writable ? L"   可写" : L"   未确认可写") +
             L"   " + d.health + L"\r\n";
        if (!d.issue.empty()) r += L"  " + d.issue + L"\r\n";
        for (auto& a : d.parts) {
            r += L"  " + a.name() + L"  " + a.fileSystem() + (a.esp ? L"  EFI" : a.active ? L"  活动" : L"") +
                 (a.os ? L"  Windows" : L"");
            if (!a.fs.empty() && a.espVolume==EspVolume::Unknown) r += L"  可用 " + sizeText(a.free);
            if (!a.issue.empty()) r += L"  " + a.issue;
            if (d.boot(a)) r += L"\r\n    引导管理器 " + checkText(a.manager) + L"   BCD " + checkText(a.bcd);
            r += L"\r\n";
        }
    }
    return r + L"\r\n文件初检不能确定启动项是否正确。磁盘预测结果不能排除硬件故障。\r\n";
}

// Only the interactive confirmation handler calls this pipeline. Each operation
// returns an empty string on success. A failure never advances to the next step.
struct EspProof;
struct Result {
    std::optional<Plan> next;
    std::shared_ptr<EspProof> proof;
    bool removeAttempted=false, removed=false;
    void includePrevious(const Result& prev) {
        log=prev.log+prev.error+L"\r\n上一步备份  "+prev.backup+L"\r\n"+log;
        if (backup.empty()) backup=prev.backup;
    }
    bool ok = false, attempted = false, formatAttempted = false, formatted = false, layoutAttempted = false;
    Str log, error, backup, cleanup;
    Str outcome() const {
        if (removed) return ok?L"旧 ESP 已删除，新引导仍需重启验证":L"旧 ESP 已删除，新引导复核未完成";
        if (removeAttempted) return L"旧 ESP 删除结果待核实，请保存报告";
        if (next && next->retiring()) return L"新引导已验证，旧 ESP 仍保留";
        if (next && next->create()) return L"原位格式化失败，已核对同盘新建方案";
        if (!ok && proof && !layoutAttempted && !formatAttempted)
            return L"本步已停止，请核对之前的操作记录";
        if (ok) return L"引导文件已通过检查，仍需重启验证";
        if (formatted) return L"EFI 已格式化，引导可能尚未恢复";
        if (formatAttempted) return L"格式化结果待核实，请勿反复操作";
        if (layoutAttempted) return L"分区布局可能已改变，未完成引导写入";
        if (attempted) return L"目标引导文件可能已部分更新";
        return L"未提交分区更改或引导写入";
    }
};
using Progress = std::function<void(int)>;
template<class Ops>
Result repair(const Plan& p, bool fresh, Ops& ops, Progress progress) {
    Result r;
    if (!p.ready || p.rebuild() || p.replacing()) { r.error = L"当前方案不允许写入。"; return r; }
    try {
        progress(1);
        r.error = ops.validate(p);
        if (r.error.empty()) {
            progress(2);
            r.error = ops.attach(p);
        }
        if (r.error.empty()) {
            progress(3);
            r.error = ops.backup(p,r);
        }
        if (r.error.empty()) {
            progress(4);
            r.error = ops.recheck(p);
        }
        if (r.error.empty()) {
            progress(5);
            r.attempted = true;
            r.error = ops.write(p,fresh,r);
        }
        if (r.error.empty()) {
            progress(6);
            r.error = ops.verify(p,r);
        }
    } catch (...) { r.error = L"操作意外中断，请检查报告。"; }
    r.cleanup = ops.detach();
    r.ok = r.error.empty() && r.cleanup.empty();
    return r;
}
template<class Ops>
Result rebuildEsp(const Plan& p, bool confirmed, Ops& ops, Progress progress) {
    Result r;
    if (!p.ready || !p.rebuild() || p.retiring() || !confirmed || (p.replacing() && !p.create())) {
        r.error = L"当前方案未获完整确认。";
        return r;
    }
    try {
        progress(1);
        r.error=ops.prepare(p,r);
        if (r.error.empty() && !p.create()) {
            progress(7);
            r.error=ops.image(p,r);
        }
        if (r.error.empty() && p.create()) {
            progress(p.shrink()?10:11);
            r.error=ops.create(p,r);
        }
        if (r.error.empty()) {
            progress(8);
            r.error=ops.format(p,r);
        }
        if (r.error.empty()) {
            progress(9);
            r.error=ops.attachFormatted(p,r);
        }
        if (r.error.empty()) {
            progress(5);
            r.attempted=true;
            r.error=ops.write(p,r);
        }
        if (r.error.empty()) {
            progress(6);
            r.error=ops.verify(p,r);
        }
    } catch (...) { r.error=L"操作意外中断，请保存报告。"; }
    r.cleanup=ops.detach();
    r.ok=r.error.empty() && r.cleanup.empty();
    if (!r.cleanup.empty() || (r.next && r.next->retiring() && !r.ok)) r.next.reset();
    return r;
}
} // namespace bf

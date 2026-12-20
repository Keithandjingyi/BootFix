#pragma once
#include "repair.h"
#include "esp_vds.h"

namespace bf {
// A replacement is available only for a definite format failure of the
// original unique ESP. The strict ordinary inspector remains unchanged.
inline std::optional<Plan> replacementCandidate(const Plan& original,const Scan& now,HRESULT code) {
    if (!mayReplaceAfterFormat(code) || !original.ready || original.create() || original.retiring() ||
        original.replacing() || !validEspRange(original)) return {};
    for (auto& q:plans(now,true)) if (samePlan(original,q) && unchanged(original.disk,q.disk)) {
        Plan next=inspect(now,q.disk,q.src,false,&q.dst);
        if (!next.ready || !next.create() || !validCreation(next)) return {};
        return next;
    }
    return {};
}
inline bool validRetirement(const Plan& p) {
    if (!p.ready || !p.retiring() || !p.replacing() || !p.disk.efi() || p.disk.fault ||
        !p.disk.internal || !p.disk.writable || !p.disk.issue.empty() ||
        p.oldEsp.id==p.dst.id || p.oldEsp.number==p.dst.number || !p.dst.esp ||
        p.dst.manager!=Check::Present || p.dst.bcd!=Check::Present || !hasOldEsp(p.disk,p.oldEsp)) return false;
    Scan s;
    s.pe=s.admin=s.tools=s.formatTool=true; s.firmware=L"UEFI"; s.disks={p.disk};
    Plan q=inspect(s,p.disk,p.src,true,&p.oldEsp);
    Plan ordinary=p;
    ordinary.action=Action::Files;
    return q.ready && !q.rebuild() && samePlan(ordinary,q);
}
inline bool sameRetirement(const Plan& p,const Plan& q) {
    Plan ordinary=p;
    ordinary.action=Action::Files;
    return validRetirement(p) && q.ready && !q.rebuild() && q.dst.manager==Check::Present &&
        q.dst.bcd==Check::Present && unchanged(p.disk,q.disk) && samePlan(ordinary,q);
}
inline bool expectedRemoval(const Plan& before,const Plan& after) {
    if (!validRetirement(before) || !after.ready || after.rebuild() || after.replacing() ||
        after.dst.manager!=Check::Present || after.dst.bcd!=Check::Present ||
        !samePartition(before.src,after.src) || !samePartition(before.dst,after.dst)) return false;
    Disk expected=before.disk;
    auto pos=std::find_if(expected.parts.begin(),expected.parts.end(),
        [&](const Part& a){return matchesOldEsp(a,before.oldEsp);});
    if (pos==expected.parts.end()) return false;
    expected.parts.erase(pos);
    return unchanged(expected,after.disk);
}
inline bool expectedShrink(const Plan& old,const Plan& now) {
    if (!samePartition(old.oldEsp,now.oldEsp) || !validCreation(old) || !old.shrink() || !validCreation(now) || now.shrink() ||
        now.dst.offset!=old.dst.offset || now.dst.bytes!=NewEspBytes) return false;
    Disk expected=old.disk;
    for (auto& a:expected.parts) if (a.id==old.src.id) a.bytes-=NewEspBytes;
    Part shrunk=old.src;
    shrunk.bytes-=NewEspBytes;
    return unchanged(expected,now.disk) && samePartition(shrunk,now.src);
}
inline bool expectedCreation(const Plan& before,const Plan& now,const Str& id) {
    if (!samePartition(before.oldEsp,now.oldEsp) || !validCreation(before) || before.shrink() || id.empty() || now.create() || !validEspRange(now) ||
        now.dst.id!=id || now.dst.offset!=before.dst.offset || now.dst.bytes!=before.dst.bytes ||
        !samePartition(before.src,now.src) || now.dst.espVolume!=EspVolume::Raw) return false;
    Disk remainder=now.disk;
    auto pos=std::find_if(remainder.parts.begin(),remainder.parts.end(),[&](const Part& a){return a.id==id;});
    if (pos==remainder.parts.end()) return false;
    remainder.parts.erase(pos);
    return unchanged(before.disk,remainder);
}
inline bool sameAfterFormat(const Plan& old,const Plan& now) {
    return samePartition(old.oldEsp,now.oldEsp) && old.rebuild() && !now.rebuild() && now.ready && now.disk.efi() && unchanged(old.disk,now.disk) &&
        samePartition(old.src,now.src) && now.dst.esp && now.dst.type==EspType &&
        old.dst.id==now.dst.id && old.dst.number==now.dst.number && old.dst.bytes==now.dst.bytes &&
        old.dst.offset==now.dst.offset && now.dst.fs==L"FAT32" && now.dst.mapped &&
        now.dst.manager==Check::Missing && now.dst.bcd==Check::Missing;
}
class RebuildOps {
    WindowsOps files;
    EspFormatter formatter;
    Handle verifiedImage;
    std::shared_ptr<EspProof> proof;
    Plan fresh,original;
    bool created=false,prepared=false;
    Str validate(const Plan& p) {
        if (!inPE() || !elevated() || !uefiMode() || !(p.create()?validCreation(p):validEspRange(p)) ||
            !unchanged(p.disk,physical(p.disk.number)) || !sameDrive(p.src.letter,p.disk,p.src))
            return L"重建目标、固件或 PE 环境已变化，请重新检测。";
        return files.validate(p,prepared);
    }
    template<class Predicate>
    Str waitForLayout(const Plan& p,Plan& found,Predicate accept) {
        for (int tries=0;tries<10;++tries) {
            if (tries) Sleep(400);
            Scan after=scan();
            if (after.firmware!=L"UEFI" || !after.pe || !after.admin) break;
            for (auto& d:after.disks) if (d.fault || (d.number==p.disk.number && d.id!=p.disk.id))
                return L"检测到设备异常或磁盘发生变化。";
            for (auto& candidate:plans(after,prepared,&p)) if (accept(candidate)) {
                found=candidate;
                return L"";
            }
        }
        return L"分区布局未与计划完全匹配，已停止后续操作。请保存报告。";
    }
    void offerReplacement(const Plan& p,Result& r) {
        if (!prepared || created || r.layoutAttempted || !verifiedImage || p.create() || p.replacing() || !r.formatAttempted ||
            r.formatted || r.attempted || !mayReplaceAfterFormat(formatter.failedFormat())) return;
        r.log+=L"原位格式化的明确失败码  "+hresultText(formatter.failedFormat())+L"\r\n";
        auto next=replacementCandidate(p,scan(),formatter.failedFormat());
        if (!next) {
            r.log+=L"未能核对同盘替代方案。旧 ESP 状态、布局或可用空间不满足要求。\r\n";
            return;
        }
        auto saved=std::make_shared<EspProof>();
        saved->source=p; saved->directory=r.backup;
        saved->image.h=verifiedImage.h; verifiedImage.h=INVALID_HANDLE_VALUE;
        Str err=saved->recheck(*next);
        if (!err.empty()) {
            r.log+=L"未开放替代方案  "+err+L"\r\n";
            return;
        }
        r.next=*next; r.proof=std::move(saved);
        r.log+=L"已核对原始镜像与旧 ESP。可单独确认同盘新建方案。旧 ESP 暂不删除。\r\n";
    }
public:
    explicit RebuildOps(std::shared_ptr<EspProof> session={}):proof(std::move(session)) {}
    Str prepare(const Plan& p,Result& r) {
        Str err=validate(p);
        if (!err.empty()) return err;
        if (p.replacing()) {
            if (!proof || proof->verifiedNew) return L"没有本次格式化失败的原始镜像记录。";
            err=proof->recheck(p);
            if (!err.empty()) return err;
            r.proof=proof;
            r.log+=L"保留旧 ESP 镜像  "+proof->directory+L"\\EFI.img\r\n";
        } else if (proof) return L"镜像授权与当前方案不符。";
        original=p;
        r.log+=L"已核对磁盘和分区。仅处理 "+p.targetPath()+L"\r\n";
        return formatter.connect(p);
    }
    Str image(const Plan& p,Result& r) {
        Str err=makeEspImage(p,r,verifiedImage);
        prepared=err.empty();
        return err;
    }
    Str create(const Plan& p,Result& r) {
        Str err=image(p,r);
        if (!err.empty()) return err;
        err=validate(p);
        if (!err.empty()) return err;
        Plan space=p;
        if (p.shrink()) {
            err=formatter.shrink(p,r);
            if (!err.empty()) return err;
            err=waitForLayout(p,space,[&](const Plan& q){return expectedShrink(p,q);});
            if (!err.empty()) return err;
            r.log+=L"已核对 Windows 分区缩小 512 MB，其余分区位置不变。\r\n";
        }
        err=validate(space);
        if (!err.empty()) return err;
        err=formatter.create(space,r);
        if (!err.empty()) return err;
        err=waitForLayout(space,original,[&](const Plan& q){return expectedCreation(space,q,formatter.newId());});
        if (!err.empty()) return err;
        created=true;
        r.log+=L"已复核新 EFI 的 ID、偏移和大小  "+original.targetPath()+L"\r\n";
        return L"";
    }
    Str format(const Plan& p,Result& r) {
        LARGE_INTEGER length{};
        if (!prepared || p.create()!=created || (created && original.dst.id!=formatter.newId()))
            return L"没有核实本次新建的 EFI。";
        if (p.replacing() && (!proof || !proof->boundTo(original) || !proof->image || !created ||
            p.oldEsp.id==original.dst.id || p.oldEsp.offset==original.dst.offset))
            return L"新 ESP 与本次已备份的旧 ESP 无法区分，禁止格式化。";
        if (!p.shrink() && (!verifiedImage || !GetFileSizeEx(verifiedImage.h,&length) || U64(length.QuadPart)!=p.dst.bytes))
            return L"EFI 镜像不可用，已停止。";
        Str err=validate(original);
        if (!err.empty()) return err;
        err=formatter.run(original,r);
        if (!err.empty() && !p.create()) offerReplacement(original,r);
        return err;
    }
    Str attachFormatted(const Plan&,Result& r) {
        const Plan& p=original;
        for (int tries=0; tries<10; ++tries) {
            if (tries) Sleep(400);
            Scan after=scan();
            if (after.firmware!=L"UEFI" || !after.pe || !after.admin) break;
            for (auto& d:after.disks) {
                if (d.fault) return L"格式化后收到磁盘故障信号。请暂停操作并保护数据。";
                if (d.number==p.disk.number && !unchanged(p.disk,d))
                    return L"格式化后分区布局发生变化，已阻止写入。";
            }
            for (auto& q:plans(after,false,&p)) if (sameAfterFormat(p,q)) {
                fresh=q;
                r.log+=L"GPT 标识、分区范围与 FAT32 验证通过。\r\n";
                return files.attach(fresh);
            }
        }
        return L"未能核实原 EFI 已成为空白 FAT32 分区。请先保存报告，再重新检测。";
    }
    Str write(const Plan&,Result& r) {
        Str err=files.recheck(fresh);
        if (!err.empty()) return err;
        return files.write(fresh,true,r);
    }
    Str verify(const Plan&,Result& r) {
        Str err=files.verify(fresh,r);
        if (!err.empty()) return err;
        if (header(files.drive+L"\\EFI\\Boot\\bootx64.efi",false)!=Check::Present)
            return L"默认启动项已写入，但未核实 UEFI 备用路径 EFI\\Boot\\bootx64.efi。请核对固件启动项。";
        r.log+=L"UEFI 备用路径的 x64 引导文件初检通过。\r\n";
        if (fresh.replacing()) {
            if (!proof || !proof->boundTo(fresh)) return L"新引导已写入，但旧 ESP 记录无法核实。";
            err=files.detach();
            if (!err.empty()) return err;
            Plan cleanup;
            err=waitForLayout(fresh,cleanup,[&](const Plan& q){
                return q.ready && !q.rebuild() && q.dst.manager==Check::Present && q.dst.bcd==Check::Present &&
                    unchanged(fresh.disk,q.disk) && samePartition(fresh.src,q.src) && samePartition(fresh.dst,q.dst);
            });
            if (!err.empty()) return err;
            proof->verifiedNew=true;
            proof->newId=cleanup.dst.id;
            cleanup.action=Action::RetireEsp;
            cleanup.title=L"新 ESP 已验证，可单独确认删除旧 ESP";
            cleanup.advice=L"旧 ESP 仍保留。删除将释放原范围，不会自动合并进 Windows 分区。";
            if (!validRetirement(cleanup)) return L"新引导已写入，旧 ESP 清理方案未通过核对。";
            r.next=cleanup; r.proof=proof;
            r.log+=L"新 ESP  "+fresh.targetPath()+L"  ID "+fresh.dst.id+
                L"\r\n旧 ESP 仍保留  "+cleanup.oldPath()+L"\r\n";
        }
        return L"";
    }
    Str detach() { return files.detach(); }
};
}

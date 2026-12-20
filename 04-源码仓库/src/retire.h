#pragma once
#include "rebuild.h"

namespace bf {
template<class Ops>
Result retireEsp(const Plan& p,bool confirmed,Ops& ops,Progress progress) {
    Result r;
    if (!confirmed || !validRetirement(p)) {
        r.error=L"删除旧 ESP 未获完整确认。";
        return r;
    }
    try {
        progress(12);
        r.error=ops.prepare(p,r);
        if (r.error.empty()) r.error=ops.remove(p,r);
        if (r.error.empty()) r.error=ops.verify(p,r);
    } catch (...) { r.error=L"删除操作中断，请保存报告，核对实际分区布局。"; }
    r.cleanup=ops.detach();
    r.ok=r.error.empty() && r.cleanup.empty();
    return r;
}
class RetireOps {
    std::shared_ptr<EspProof> proof;
    WindowsOps files;
    EspFormatter formatter;
    Str validate(const Plan& p) {
        if (!validRetirement(p) || !proof || !proof->boundTo(p) || !proof->verifiedNew ||
            proof->newId!=p.dst.id || !proof->image || !inPE() || !uefiMode() || !elevated())
            return L"旧 ESP 或新引导的本次记录无法确认。";
        Scan current=scan();
        for (auto& q:plans(current,true,&p)) if (sameRetirement(p,q))
            return proof->recheck(p);
        return L"磁盘、Windows、新旧 ESP 或引导文件状态已变化，禁止删除。";
    }
    Str verifyNew(const Plan& p,Result& r) {
        Str err=files.verify(p,r,true);
        if (!err.empty()) return err;
        if (header(files.drive+L"\\EFI\\Boot\\bootx64.efi",false)!=Check::Present)
            return L"未能核实新 ESP 的备用启动路径，请查看报告。";
        return L"";
    }
public:
    explicit RetireOps(std::shared_ptr<EspProof> session):proof(std::move(session)) {}
    Str prepare(const Plan& p,Result& r) {
        Str err=validate(p);
        if (!err.empty()) return err;
        r.proof=proof; r.backup=proof->directory;
        err=files.attach(p);
        if (!err.empty()) return err;
        err=verifyNew(p,r);
        if (!err.empty()) return err;
        return files.detach();
    }
    Str remove(const Plan& p,Result& r) {
        Str err=validate(p);
        if (!err.empty()) return err;
        err=files.attach(p);
        if (!err.empty()) return err;
        err=verifyNew(p,r);
        if (!err.empty()) return err;
        err=files.detach();
        if (!err.empty()) return err;
        return formatter.removeOld(p,*proof,r);
    }
    Str verify(const Plan& p,Result& r) {
        if (!r.removeAttempted) return L"没有本次删除操作记录。";
        for (int i=0;i<10;++i) {
            if (i) Sleep(400);
            Scan current=scan();
            for (auto& q:plans(current,true)) if (expectedRemoval(p,q)) {
                r.removed=true;
                Str err=files.attach(q);
                if (!err.empty()) return err;
                err=verifyNew(q,r);
                if (!err.empty()) return err;
                r.log+=L"已核实旧 ESP 表项移除，新 ESP、Windows 和其余分区范围保持不变。\r\n";
                return L"";
            }
        }
        return L"删除后未能核对实际分区布局。不要重复删除，请保存报告。";
    }
    Str detach() { return files.detach(); }
};
}

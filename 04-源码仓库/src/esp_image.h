#pragma once
#include "platform.h"

namespace bf {
// The physical disk is opened read-only. Output is a newly created ordinary
// file on the selected Windows volume, never a raw disk or an existing file.
inline bool suspiciousEspHeader(const BYTE* b, size_t length) {
    if (length<512) return true;
    static const char* otherSystems[] = {"-FVE-FS-", "NTFS    ", "EXFAT   ", "ReFS", "FAT16   "};
    for (auto text : otherSystems) if (!memcmp(b+3,text,strlen(text))) return true;
    return !memcmp(b,"LUKS\xba\xbe",6) || !memcmp(b+54,"FAT16   ",8) || !memcmp(b+54,"FAT12   ",8);
}
inline Str copyAndCheckEsp(HANDLE input, HANDLE output, U64 offset, U64 bytes, DWORD sector, bool verifyOnly=false) {
    if ((sector!=512 && sector!=4096) || bytes<sector || bytes>MaxEspImage ||
        !offset || offset%sector || bytes%sector || offset>INT64_MAX-bytes)
        return L"EFI 分区范围不合法。";
    constexpr DWORD chunk=256*1024;
    // Physical disk reads require sector-aligned offsets, sizes and buffers.
    auto release=[](void* p){if(p) VirtualFree(p,0,MEM_RELEASE);};
    std::unique_ptr<void,decltype(release)> block(VirtualAlloc(nullptr,chunk,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE),release);
    if (!block) return L"无法为 EFI 备份分配内存。";
    std::vector<BYTE> compare(chunk);
    LARGE_INTEGER destination{};
    if (!GetFileSizeEx(output,&destination) || U64(destination.QuadPart)!=(verifyOnly?bytes:0))
        return L"备份文件长度不符。";
    for (int pass=verifyOnly?1:0;pass<2;pass++) {
        LARGE_INTEGER start{},zero{};
        start.QuadPart=static_cast<LONGLONG>(offset);
        if (!SetFilePointerEx(input,start,nullptr,FILE_BEGIN) || !SetFilePointerEx(output,zero,nullptr,FILE_BEGIN))
            return L"无法定位 EFI 分区或镜像  "+errorText();
        for (U64 pos=0;pos<bytes;) {
            DWORD want=static_cast<DWORD>(std::min<U64>(bytes-pos,chunk)),got=0;
            if (!ReadFile(input,block.get(),want,&got,nullptr))
                return L"EFI 原始读取失败，请保护数据并检查硬盘  "+errorText();
            if (got!=want) return L"EFI 原始读取不完整，停止重建。";
            if (!pos && suspiciousEspHeader(static_cast<const BYTE*>(block.get()),want))
                return L"EFI 范围内发现其他文件系统或加密标记，请先人工核对。";
            DWORD done=0;
            if (!pass) {
                if (!WriteFile(output,block.get(),want,&done,nullptr) || done!=want) return L"EFI 镜像写入失败  "+errorText();
            } else if (!ReadFile(output,compare.data(),want,&done,nullptr) || done!=want || memcmp(block.get(),compare.data(),want))
                return L"EFI 镜像比对未通过，停止重建。";
            pos+=want;
        }
        if (!pass && !FlushFileBuffers(output)) return L"EFI 镜像落盘失败  "+errorText();
        if (!GetFileSizeEx(output,&destination) || U64(destination.QuadPart)!=bytes) return L"EFI 镜像长度不符。";
    }
    return L"";
}
inline bool validEspRange(const Plan& p) {
    auto& d=p.disk; auto& e=p.dst; auto& w=p.src;
    if (!p.ready || p.action!=Action::RebuildEsp || !d.efi() || !d.internal || d.fault || !d.writable ||
        !d.issue.empty() || d.id.empty() || (d.sector!=512 && d.sector!=4096) ||
        !e.esp || e.type!=EspType || e.data || e.os || !e.mapped || !e.number || e.readOnly ||
        e.espVolume==EspVolume::Unknown || e.id.empty() || w.id.empty() || e.id==w.id || e.number==w.number ||
        !e.offset || e.offset>=d.bytes || e.bytes>d.bytes-e.offset || e.bytes>MaxEspImage ||
        e.offset%d.sector || e.bytes%d.sector || e.bytes<(d.sector==4096?260:100)*MB ||
        !w.mapped || !w.os || !w.data || w.type!=DataType || w.fs!=L"NTFS" || !w.sourceOK || w.readOnly ||
        !w.offset || !w.bytes || w.offset>=d.bytes || w.bytes>d.bytes-w.offset ||
        (w.offset<e.offset+e.bytes && e.offset<w.offset+w.bytes)) return false;
    if (p.replacing() && (!hasOldEsp(d,p.oldEsp) || e.id==p.oldEsp.id ||
        e.number==p.oldEsp.number || p.oldEsp.offset>=d.bytes || p.oldEsp.bytes>d.bytes-p.oldEsp.offset ||
        (e.offset<p.oldEsp.offset+p.oldEsp.bytes && p.oldEsp.offset<e.offset+e.bytes))) return false;
    int targets=0,systems=0;
    for (auto& a:d.parts) {
        if (p.replacing() && matchesOldEsp(a,p.oldEsp)) continue;
        if (a.esp) {
            if (!samePartition(a,e)) return false;
            targets++;
        }
        if (a.os) {
            if (!samePartition(a,w)) return false;
            systems++;
        }
    }
    return targets==1 && systems==1;
}
inline bool validCreation(const Plan& p) {
    bool shrink=false;
    Part planned;
    return p.ready && p.create() && planNewEsp(p.disk,p.src,planned,shrink,p.replacing()?&p.oldEsp:nullptr) && p.shrink()==shrink &&
        planned.offset==p.dst.offset && planned.bytes==p.dst.bytes && p.dst.type==EspType &&
        !p.dst.number && p.dst.id.empty() && p.dst.esp;
}
// Only a verified, locked original image can authorize a follow-up during
// this running instance. A folder name or another session's report cannot.
struct EspProof {
    Handle image;
    Plan source;
    Str directory, newId;
    bool verifiedNew=false;
    bool boundTo(const Plan& p) const {
        return !directory.empty() && p.replacing() && source.ready && validEspRange(source) &&
            !source.replacing() && matchesOldEsp(p.oldEsp,source.dst) && hasOldEsp(p.disk,source.dst) &&
            p.disk.id==source.disk.id && p.disk.number==source.disk.number &&
            p.src.id==source.src.id && p.src.offset==source.src.offset && p.src.number==source.src.number &&
            p.src.root==source.src.root && p.src.letter==source.src.letter;
    }
    Str recheck(const Plan& p) const {
        if (!boundTo(p) || !image || !inPE() || !elevated() || !uefiMode() ||
            !sameDrive(p.src.letter,p.disk,p.src)) return L"本次旧 ESP 镜像或原磁盘身份无法确认。";
        Handle input(CreateFileW(physicalPath(p.disk.number).c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,0,nullptr));
        if (!input || !unchanged(p.disk,readPhysical(input.h,p.disk.number))) return L"旧 ESP 所在磁盘已变化。";
        return copyAndCheckEsp(input.h,image.h,p.oldEsp.offset,p.oldEsp.bytes,p.disk.sector,true);
    }
};
inline Str makeEspImage(const Plan& p, Result& r, Handle& verifiedImage) {
    if ((p.create()? !validCreation(p):!validEspRange(p)) ||
        !inPE() || !uefiMode() || !elevated() || !sameDrive(p.src.letter,p.disk,p.src))
        return L"无法确认 EFI 或 Windows 备份位置。";
    Handle input(CreateFileW(physicalPath(p.disk.number).c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,0,nullptr));
    if (!input || !unchanged(p.disk,readPhysical(input.h,p.disk.number))) return L"物理磁盘已变化，请重新检测。";
    ULARGE_INTEGER avail{};
    if (!GetDiskFreeSpaceExW(p.src.root.c_str(),&avail,nullptr,nullptr) || avail.QuadPart<p.dst.bytes+ImageReserve+ManifestReserve)
        return L"Windows 卷无法容纳完整 EFI 镜像。";
    Str dir=p.src.root+L"BootFix-Backup-"+stamp();
    if (!CreateDirectoryW(dir.c_str(),nullptr)) return L"无法创建 EFI 镜像目录  "+errorText();
    r.backup=dir;
    if (!plainPath(p.src.root,dir.substr(p.src.root.size())) || !sameDrive(p.src.letter,p.disk,p.src))
        return L"Windows 备份目录出现异常。";
    Str manifest=L"BootFix "+Str(Version)+L"  ·  "+p.label()+L"\r\n磁盘 ID  "+p.disk.id+
        L"\r\n分区编号    类型 GUID    分区 GUID    起始偏移（字节）    分区长度（字节）\r\n";
    for (auto& a:p.disk.parts) manifest+=to_wstring(a.number)+L"  "+a.type+L"  "+a.id+L"  "+
        to_wstring(a.offset)+L"  "+to_wstring(a.bytes)+L"\r\n";
    manifest+=L"计划 EFI 范围（起始偏移、长度）  "+to_wstring(p.dst.offset)+L"  "+to_wstring(p.dst.bytes)+L"\r\n";
    if (!saveText(dir+L"\\Layout.txt",manifest)) return L"无法保存原分区布局。";
    r.log+=L"原始分区布局已记录  "+dir+L"\\Layout.txt\r\n";
    if (p.shrink()) {
        r.log+=L"压缩前已保存布局记录。此记录不能恢复个人文件。\r\n";
        return L"";
    }
    Str imageName=p.create()?L"Unallocated.img":L"EFI.img";
    Str path=dir+L"\\"+imageName;
    verifiedImage.h=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (!verifiedImage) return L"未能创建 EFI 镜像  "+errorText();
    Str err=copyAndCheckEsp(input.h,verifiedImage.h,p.dst.offset,p.dst.bytes,p.disk.sector);
    if (!err.empty()) {
        r.log+=L"镜像未通过校验，不能作为完整备份使用。\r\n";
        return err;
    }
    Str info=L"BootFix "+Str(Version)+(p.create()?L"  ·  原未分配空间镜像\r\n":L"  ·  原 EFI 分区镜像（原文件系统已损坏）\r\n")+
        p.label()+L"\r\n"+p.targetPath()+L"\r\n磁盘 ID  "+p.disk.id+L"\r\n分区 ID  "+p.dst.id+
        L"\r\n起始偏移（字节）  "+to_wstring(p.dst.offset)+L"\r\n镜像长度（字节）  "+to_wstring(p.dst.bytes)+
        L"\r\n原卷状态  "+(p.create()?L"未分配":p.dst.fileSystem())+L"\r\n"+imageName+L" 已逐字节校验。请妥善保管，不要发送镜像。\r\n";
    if (!saveText(dir+L"\\BootFix.txt",info)) return L"无法保存镜像核对信息。";
    r.log+=L"原范围镜像已校验  "+path+L"  "+to_wstring(p.dst.bytes)+L" 字节\r\n";
    return L"";
}
}

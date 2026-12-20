#pragma once
#include "plan.h"

namespace bf {
// Synthetic examples are never passed to the Windows repair adapter.
inline Scan example() {
    Scan s; s.admin=s.pe=s.tools=true; s.firmware=L"未知";
    s.note=L"模拟数据，仅供演示。没有读取或修复本机磁盘。";
    Disk d; d.number=0; d.style=Style::GPT; d.internal=d.writable=true;
    d.id=L"demo-0"; d.model=L"NVMe SSD"; d.bytes=477*GB;
    Part w; w.number=3; w.offset=300*MB; w.bytes=475*GB; w.free=122*GB;
    w.id=L"os"; w.os=w.data=w.sourceOK=w.mapped=true; w.letter=L"D:"; w.root=L"D:\\";
    w.fs=L"NTFS";
    Part e; e.number=1; e.offset=MB; e.bytes=260*MB; e.free=178*MB;
    e.id=L"esp"; e.mapped=e.esp=true; e.manager=Check::Present; e.bcd=Check::Missing;
    e.fs=L"FAT32"; e.root=L"demo";
    e.type=EspType; w.type=DataType; d.sector=512;
    d.parts={e,w}; s.disks.push_back(d);
    d.number=1; d.id=L"demo-1"; d.model=L"SATA SSD"; w.letter=L"E:"; w.root=L"E:\\";
    d.parts={w}; s.disks.push_back(d);
    d.number=2; d.id=L"demo-2"; d.model=L"Legacy"; d.style=Style::MBR;
    e.esp=false; e.primary=e.active=e.data=true; e.fs=L"NTFS"; e.bcd=Check::Present;
    w.letter=L"F:"; w.root=L"F:\\"; d.parts={e,w}; s.disks.push_back(d);
    return s;
}
inline Scan damagedExample() {
    Scan s=example();
    s.disks.resize(1);
    s.firmware=L"UEFI";
    s.formatTool=true;
    Part& e=s.disks.front().parts.front();
    e.espVolume=EspVolume::Raw;
    e.manager=e.bcd=Check::Unknown;
    e.fs.clear(); e.free=0;
    e.issue=L"卷格式无法识别";
    return s;
}
inline Scan missingExample(bool shrink) {
    Scan s=damagedExample();
    Disk& d=s.disks.front();
    d.usableStart=MB; d.usableEnd=d.bytes-MB; d.maxPartitions=128;
    Part w=d.parts.back();
    w.offset=17*MB; w.bytes=d.usableEnd-w.offset-(shrink?0:NewEspBytes);
    Part reserved;
    reserved.id=L"reserved"; reserved.type=ReservedType; reserved.number=1;
    reserved.offset=MB; reserved.bytes=16*MB;
    d.parts={reserved,w};
    return s;
}
inline Scan failedExample(bool shrink=true) {
    Scan s=damagedExample();
    auto& d=s.disks.front();
    d.number=6; d.id=L"demo-6";
    d.usableStart=MB; d.usableEnd=d.bytes-MB; d.maxPartitions=128;
    auto& e=d.parts.front();
    e.bytes=512*MB; e.espVolume=EspVolume::Corrupt; e.fs=L"FAT32";
    e.issue=L"ESP 文件系统损坏";
    auto& w=d.parts.back();
    w.offset=e.offset+e.bytes+16*MB;
    w.bytes=d.usableEnd-w.offset-(shrink?0:NewEspBytes);
    w.letter=L"J:"; w.root=L"J:\\";
    return s;
}
// Keep the synthetic branch independent of any storage/COM adapter.
inline Plan demoRetirement(const Plan& next) {
    Disk d=next.disk;
    Part w=next.src;
    if (next.shrink()) {
        w.bytes-=NewEspBytes;
        for (auto& a:d.parts) if (a.os) a=w;
    }
    Part esp=next.dst;
    esp.number=4; esp.id=L"demo-new-esp"; esp.root=L"demo-new"; esp.mapped=true;
    esp.fs=L"FAT32"; esp.free=esp.bytes-32*MB;
    esp.manager=esp.bcd=Check::Present;
    d.parts.push_back(esp);
    Plan p=next;
    p.src=w; p.disk=d; p.dst=esp; p.action=Action::RetireEsp;
    return p;
}
}

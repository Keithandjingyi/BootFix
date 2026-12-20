#pragma once
#include "platform.h"

namespace bf {
inline bool sameBytes(const Str& a, const Str& b) {
    Handle f(CreateFileW(a.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    Handle g(CreateFileW(b.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!f || !g) return false;
    constexpr DWORD size=16384;
    std::vector<BYTE> x(size),y(size);
    DWORD m=0,n=0;
    for (;;) {
        if (!ReadFile(f.h,x.data(),size,&m,nullptr) || !ReadFile(g.h,y.data(),size,&n,nullptr) ||
            m!=n || memcmp(x.data(),y.data(),m)) return false;
        if (!n) return true;
    }
}
struct Find {
    HANDLE h;
    explicit Find(HANDLE v): h(v) {}
    ~Find() { if (h!=INVALID_HANDLE_VALUE) FindClose(h); }
};
struct Backup {
    Str from, to;
    U64 budget;
    unsigned count = 0, entries = 0;
    Str copy(const Str& rel, unsigned depth=0) {
        if (depth>24 || ++entries>20000 || rel.size()+to.size()>=MAX_PATH-2)
            return L"目录层级、文件数或路径长度超过安全限制。";
        Str a=from+rel,b=to+rel;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (!GetFileAttributesExW(a.c_str(),GetFileExInfoStandard,&info)) {
            DWORD code=GetLastError();
            if (depth==0 && absent(code)) return L"";
            return L"无法读取原文件  "+errorText(code);
        }
        if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return L"引导目录含重解析点，停止备份。";
        if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            U64 size=(U64(info.nFileSizeHigh)<<32)+info.nFileSizeLow;
            if (size>budget) return L"Windows 盘备份空间不足或引导文件超过 1 GB。";
            budget-=size;
            if (!CopyFileW(a.c_str(),b.c_str(),TRUE)) return L"备份文件失败  "+errorText();
            if (!sameBytes(a,b)) return L"备份内容校验失败。";
            ++count;
            return L"";
        }
        if (!CreateDirectoryW(b.c_str(),nullptr)) return L"无法创建备份子目录  "+errorText();
        WIN32_FIND_DATAW item{};
        Find it(FindFirstFileW((a+L"\\*").c_str(),&item));
        if (it.h==INVALID_HANDLE_VALUE) {
            DWORD code=GetLastError();
            if (code==ERROR_FILE_NOT_FOUND) return L"";
            return L"无法枚举引导目录  "+errorText(code);
        }
        do {
            Str n=item.cFileName;
            if (n==L"." || n==L"..") continue;
            if (n.empty() || n.back()==L'.' || n.back()==L' ' || n.find_first_of(L":/\\")!=Str::npos)
                return L"目录内有异常文件名。";
            Str err=copy(rel+L"\\"+n,depth+1);
            if (!err.empty()) return err;
        } while (FindNextFileW(it.h,&item));
        if (GetLastError()!=ERROR_NO_MORE_FILES) return L"读取引导目录中断  "+errorText();
        return L"";
    }
};
struct ProcessResult {
    DWORD code = (DWORD)-1;
    Str output;
};
inline Str decode(const std::string& data) {
    if (data.empty()) return {};
    if (data.size()>=4 && (data[1]==0 || (BYTE(data[0])==0xff && BYTE(data[1])==0xfe))) {
        Str out(data.size()/2,0);
        memcpy(out.data(),data.data(),out.size()*2);
        return out;
    }
    int n=MultiByteToWideChar(CP_OEMCP,0,data.data(),(int)data.size(),nullptr,0);
    Str out(n,0);
    if (n) MultiByteToWideChar(CP_OEMCP,0,data.data(),(int)data.size(),out.data(),n);
    return out;
}
// Only known System32 binaries and arguments assembled from validated letters.
// Drain the pipe while the command runs. Never terminate BCDBoot mid-write.
inline ProcessResult runTool(const Str& name, Str cmd) {
    ProcessResult r;
    SECURITY_ATTRIBUTES sec{sizeof sec,nullptr,TRUE};
    Handle reader, writer;
    if (!CreatePipe(&reader.h,&writer.h,&sec,0) || !SetHandleInformation(reader.h,HANDLE_FLAG_INHERIT,0)) {
        r.output=errorText(); return r;
    }
    Handle input(CreateFileW(L"NUL",GENERIC_READ,share,&sec,OPEN_EXISTING,0,nullptr));
    if (!input) { r.output=errorText(); return r; }
    STARTUPINFOW si{}; si.cb=sizeof si;
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdInput=input.h; si.hStdOutput=si.hStdError=writer.h;
    PROCESS_INFORMATION pi{};
    Str app=systemFile(name), dir=app.substr(0,app.find_last_of(L'\\'));
    if (app.empty() || !CreateProcessW(app.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
                                       nullptr,dir.c_str(),&si,&pi)) {
        r.output=errorText(); return r;
    }
    Handle proc(pi.hProcess), thread(pi.hThread);
    writer.close();
    std::string collected;
    char chunk[2048]; DWORD n=0;
    while (ReadFile(reader.h,chunk,sizeof chunk,&n,nullptr) && n)
        if (collected.size()<65536) collected.append(chunk,n);
    WaitForSingleObject(proc.h,INFINITE);
    GetExitCodeProcess(proc.h,&r.code);
    r.output=decode(collected);
    return r;
}
inline bool correctLoader(const Str& output, const Plan& p) {
    const Str text=upper(output);
    const Str path=p.disk.efi() ? L"\\WINDOWS\\SYSTEM32\\WINLOAD.EFI" : L"\\WINDOWS\\SYSTEM32\\WINLOAD.EXE";
    // Both device and osdevice must refer to the selected volume.
    const Str letter=L"="+p.src.letter;
    unsigned refs=0;
    size_t pos=0;
    while ((pos=text.find(letter,pos))!=Str::npos) {
        pos+=letter.size();
        if (pos==text.size() || iswspace(text[pos])) ++refs;
    }
    return refs>=2 && text.find(path)!=Str::npos;
}
// A readable BCD can still name the old ESP. BCDEdit can print a
// mapped letter or its NT device. Accept an exact match, not a prefix.
inline bool managerOnNewEsp(const Str& output,const Str& letter,const Str& ntDevice) {
    if (letter.size()!=2 || letter[1]!=L':' || letter[0]<L'A' || letter[0]>L'Z') return false;
    const Str text=upper(output), nt=upper(ntDevice);
    bool manager=false,deviceSeen=false;
    size_t pos=0;
    while (pos<text.size()) {
        size_t end=text.find_first_of(L"\r\n",pos);
        if (end==Str::npos) end=text.size();
        Str line=text.substr(pos,end-pos);
        pos=end+1;
        auto last=line.find_last_not_of(L" \t");
        if (last==Str::npos) continue;
        line.resize(last+1);
        auto split=line.find_first_of(L" \t",line.find_first_not_of(L" \t"));
        if (split==Str::npos) continue;
        auto first=line.find_first_not_of(L" \t",split);
        if (first==Str::npos) continue;
        Str value=line.substr(first);
        if (value==L"\\EFI\\MICROSOFT\\BOOT\\BOOTMGFW.EFI") manager=true;
        auto eq=value.find(L'=');
        if (eq==Str::npos) continue;
        Str path=value.substr(eq+1);
        if (deviceSeen || (path!=letter && (nt.empty() || nt.rfind(L"\\DEVICE\\",0)!=0 || path!=nt))) return false;
        deviceSeen=true;
    }
    return manager && deviceSeen;
}
struct WindowsOps {
    Str drive, ownMapping;
    Str validate(const Plan& p,bool prepared=false) {
        auto s=scan();
        for (const Plan& q:plans(s,prepared,&p)) if (samePlan(p,q)) return L"";
        return L"磁盘、盘符或引导状态发生变化，请重新检测。";
    }
    Str attach(const Plan& p) {
        if (!p.dst.letter.empty()) drive=p.dst.letter;
        else {
            Str nt=device(p.disk.number,p.dst.number);
            if (p.dst.root.rfind(L"\\\\?\\Volume{",0)==0 && p.dst.root.back()==L'\\') {
                Str volume=p.dst.root.substr(4,p.dst.root.size()-5);
                wchar_t name[1024]{};
                if (QueryDosDeviceW(volume.c_str(),name,1024) && Str(name).rfind(L"\\Device\\HarddiskVolume",0)==0)
                    nt=name;
            }
            DWORD mask=GetLogicalDrives();
            if (!mask) return L"无法获取可用盘符。";
            for (wchar_t c=L'Z';c>=L'D';--c) {
                if (mask & (1u<<(c-L'A'))) continue;
                Str name=Str(1,c)+L":";
                wchar_t buf[1024]{};
                if (QueryDosDeviceW(name.c_str(),buf,1024) || GetLastError()!=ERROR_FILE_NOT_FOUND) continue;
                if (DefineDosDeviceW(DDD_RAW_TARGET_PATH|DDD_NO_BROADCAST_SYSTEM,name.c_str(),nt.c_str())) {
                    ownMapping=nt; drive=name; break;
                }
            }
        }
        if (drive.empty()) return L"无法为引导分区分配临时盘符。";
        return recheck(p);
    }
    Str recheck(const Plan& p) {
        if (!inPE() || !elevated() || !unchanged(p.disk,physical(p.disk.number)) ||
            !sameDrive(p.src.letter,p.disk,p.src) || !sameDrive(drive,p.disk,p.dst))
            return L"盘符与物理分区不匹配，请重新检测。";
        Str root=drive+L"\\";
        if (!sourceComplete(p.src.root,p.disk.efi()) || !plainPath(root,bootDir(p.disk.efi())+L"\\BCD") ||
            !plainPath(root,managerFile(p.disk.efi())) || (p.disk.efi() && !plainPath(root,L"EFI\\Boot")))
            return L"源文件或引导路径已变化，请重新检测。";
        if (checkManager(root,p.disk.efi())!=p.dst.manager || header(root+bootDir(p.disk.efi())+L"\\BCD",true)!=p.dst.bcd)
            return L"引导文件状态已变化，请重新检测。";
        ULARGE_INTEGER space{};
        if (!GetDiskFreeSpaceExW(root.c_str(),&space,nullptr,nullptr) || space.QuadPart<32*MB)
            return L"引导分区可用空间不足或不可读。";
        return L"";
    }
    Str backup(const Plan& p, Result& r) {
        Str dir=p.src.root+L"BootFix-Backup-"+stamp();
        ULARGE_INTEGER freeBytes{};
        if (!GetDiskFreeSpaceExW(p.src.root.c_str(),&freeBytes,nullptr,nullptr) || freeBytes.QuadPart<128*MB)
            return L"Windows 卷备份空间不足。";
        if (!CreateDirectoryW(dir.c_str(),nullptr)) return L"无法新建备份目录  "+errorText();
        r.backup=dir;
        Backup b{drive+L"\\",dir+L"\\",std::min<U64>(GB,freeBytes.QuadPart-64*MB)};
        Str err=b.copy(p.disk.efi()?L"EFI":L"Boot");
        if (err.empty() && !p.disk.efi()) err=b.copy(L"bootmgr");
        if (!err.empty()) return err;
        Str note=p.label()+L"\r\n"+p.disk.name()+L" / "+p.dst.name()+L"   "+p.mode()+
          L"\r\n已逐个校验备份文件，共 "+to_wstring(b.count)+L" 个。\r\n原引导管理器 "+checkText(p.dst.manager)+
          L"   原 BCD "+checkText(p.dst.bcd)+L"\r\n仅含原引导文件，不是整盘备份。";
        if (!saveText(dir+L"\\BootFix.txt",note)) return L"无法记录备份信息  "+errorText();
        r.log+=note+L"\r\n";
        return L"";
    }
    Str write(const Plan& p, bool fresh, Result& r) {
        Str line=command(p,drive,fresh);
        auto a=runTool(L"bcdboot.exe",line);
        r.log+=L"\r\n"+line+L"\r\n退出码 "+to_wstring(a.code)+L"\r\n"+a.output+L"\r\n";
        if (a.code) return L"BCDBoot 未成功，退出码 "+to_wstring(a.code)+L"。请查看报告，勿反复写入。";
        return L"";
    }
    Str verify(const Plan& p, Result& r,bool requireManager=false) {
        Str root=drive+L"\\", bcd=root+bootDir(p.disk.efi())+L"\\BCD";
        if (!sameDrive(drive,p.disk,p.dst) || checkManager(root,p.disk.efi())!=Check::Present ||
            header(bcd,true)!=Check::Present) return L"写入后无法核实引导管理器或 BCD。";
        for (Str id : {L"{bootmgr}",L"{default}"}) {
            auto a=runTool(L"bcdedit.exe",L"bcdedit.exe /store "+bcd+L" /enum "+id);
            r.log+=L"BCDEdit "+id+L"    退出码 "+to_wstring(a.code)+L"\r\n";
            if (a.code) return L"写入后 BCDEdit 无法读取 "+id+L"。";
            if (id==L"{bootmgr}" && (p.replacing() || requireManager)) {
                wchar_t nt[1024]{};
                if (!QueryDosDeviceW(drive.c_str(),nt,1024)) nt[0]=0;
                if (!sameDrive(drive,p.disk,p.dst) || !managerOnNewEsp(a.output,drive,nt))
                    return L"无法确认 BCD 中的启动管理器指向新 ESP，请保存报告并核对启动项。";
                r.log+=L"已核实 BCD 中的启动管理器指向本次新 ESP。\r\n";
            }
            if (id==L"{default}" && !correctLoader(a.output,p))
                return L"已写入文件，但无法确认默认启动项指向所选 Windows。请核对 BCD。";
        }
        r.log+=L"引导管理器、BCD 和默认系统路径验证通过。\r\n";
        return L"";
    }
    Str detach() {
        if (!ownMapping.empty() && !DefineDosDeviceW(DDD_REMOVE_DEFINITION|DDD_EXACT_MATCH_ON_REMOVE|
            DDD_RAW_TARGET_PATH|DDD_NO_BROADCAST_SYSTEM,drive.c_str(),ownMapping.c_str()))
            return L"临时盘符 "+drive+L" 未能解除。请在退出 PE 前避免操作该盘符。";
        ownMapping.clear(); drive.clear();
        return L"";
    }
};
} // namespace bf

#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winioctl.h>
#include <shellapi.h>
#include <memory>
#include "plan.h"

namespace bf {
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE value = INVALID_HANDLE_VALUE) : h(value) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { close(); }
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
    void close() { if (*this) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
};
constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
inline Str errorText(DWORD code = GetLastError()) {
    wchar_t msg[384]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, msg, 384, nullptr);
    Str s(msg);
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    return L"[" + to_wstring(code) + L"] " + s;
}
inline Str systemFile(const Str& name) {
    wchar_t dir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    return n && n < MAX_PATH ? Str(dir) + L"\\" + name : L"";
}
inline Str applicationPath() {
    Str path(32768,0);
    DWORD n=GetModuleFileNameW(nullptr,path.data(),(DWORD)path.size());
    if (!n || n>=path.size()) return L"";
    path.resize(n);
    return path;
}
inline Str folder() {
    Str path=applicationPath();
    return path.substr(0,path.find_last_of(L'\\')+1);
}
inline Str stamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t out[64]{};
    swprintf_s(out,L"%04d%02d%02d-%02d%02d%02d-%03d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return out;
}
inline bool saveText(const Str& path, const Str& data) {
    Str s = L"\ufeff" + data;
    int len = WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);
    if (len <= 0) return false;
    std::string utf8(len,0);
    if (WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),utf8.data(),len,nullptr,nullptr) != len) return false;
    Handle out(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    DWORD written = 0;
    return out && WriteFile(out.h,utf8.data(),len,&written,nullptr) && written == (DWORD)len && FlushFileBuffers(out.h);
}
inline bool elevated() {
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID group = nullptr;
    BOOL ok = FALSE;
    if (AllocateAndInitializeSid(&nt,2,SECURITY_BUILTIN_DOMAIN_RID,DOMAIN_ALIAS_RID_ADMINS,
                                0,0,0,0,0,0,&group)) {
        CheckTokenMembership(nullptr,group,&ok);
        FreeSid(group);
    }
    return ok != FALSE;
}
inline bool inPE() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\MiniNT",0,KEY_READ,&key)) return false;
    RegCloseKey(key);
    return true;
}
inline bool absent(DWORD code) { return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND; }
inline bool mediaError(DWORD code) {
    return code==ERROR_CRC || code==ERROR_IO_DEVICE || code==ERROR_DISK_OPERATION_FAILED ||
        code==ERROR_SECTOR_NOT_FOUND || code==ERROR_READ_FAULT || code==ERROR_WRITE_FAULT ||
        code==ERROR_DISK_CORRUPT || code==ERROR_DEVICE_NOT_CONNECTED || code==ERROR_DEVICE_HARDWARE_ERROR;
}
inline void recordIO(Disk& d,DWORD code) {
    if (mediaError(code)) {
        d.fault=true;
        d.health=L"磁盘访问异常  "+errorText(code);
    }
}
inline EspVolume espError(DWORD code) {
    if (code==ERROR_UNRECOGNIZED_VOLUME) return EspVolume::Raw;
    if (code==ERROR_FILE_CORRUPT || code==ERROR_DISK_CORRUPT) return EspVolume::Corrupt;
    return EspVolume::Unknown;
}
inline bool uefiMode() {
    FIRMWARE_TYPE fw=FirmwareTypeUnknown;
    return GetFirmwareType(&fw) && fw==FirmwareTypeUefi;
}
inline bool file(const Str& f) {
    DWORD a = GetFileAttributesW(f.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
// Preserve actual filesystem errors. A missing path, an inaccessible path
// and structural corruption must never be treated as interchangeable.
inline bool plainPath(const Str& root, const Str& rel, DWORD* failure=nullptr) {
    size_t n = 0;
    for (;;) {
        n = rel.find(L'\\',n);
        DWORD a = GetFileAttributesW((root+rel.substr(0,n)).c_str());
        if (a == INVALID_FILE_ATTRIBUTES) {
            DWORD code=GetLastError();
            if (failure) *failure=code;
            return absent(code);
        }
        if (a & FILE_ATTRIBUTE_REPARSE_POINT) return false;
        if (n == Str::npos) return true;
        if (!(a & FILE_ATTRIBUTE_DIRECTORY)) return false;
        ++n;
    }
}
inline Check header(const Str& path, bool hive, DWORD* failure=nullptr) {
    auto fail=[failure](DWORD code=ERROR_SUCCESS) {
        if (failure) *failure=code;
        return Check::Unreadable;
    };
    Handle f(CreateFileW(path.c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!f) {
        DWORD code=GetLastError(); return absent(code)?Check::Missing:fail(code);
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(f.h,&info)) return fail(GetLastError());
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) return fail();
    if (!info.nFileSizeHigh && info.nFileSizeLow < 4096) return Check::Damaged;
    BYTE buf[64]{};
    DWORD n = 0;
    if (!ReadFile(f.h,buf,sizeof buf,&n,nullptr)) return fail(GetLastError());
    if (n!=sizeof buf) return fail();
    if (hive) return memcmp(buf,"regf",4) == 0 ? Check::Present : Check::Damaged;
    if (memcmp(buf,"MZ",2)) return Check::Damaged;
    DWORD pos = 0;
    memcpy(&pos,buf+60,4);
    if (pos < 64 || pos > 1024*1024) return Check::Damaged;
    LARGE_INTEGER off{}; off.QuadPart = pos;
    if (!SetFilePointerEx(f.h,off,nullptr,FILE_BEGIN) || !ReadFile(f.h,buf,6,&n,nullptr)) return fail(GetLastError());
    return n == 6 && memcmp(buf,"PE\0\0\x64\x86",6) == 0 ? Check::Present : Check::Damaged;
}
// Legacy bootmgr starts with real-mode code, not a PE header.
inline Check checkManager(const Str& root, bool efi,DWORD* failure=nullptr) {
    if (efi) return header(root+managerFile(true),false,failure);
    Handle h(CreateFileW((root+L"bootmgr").c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!h) return absent(GetLastError()) ? Check::Missing : Check::Unreadable;
    LARGE_INTEGER n{};
    if (!GetFileSizeEx(h.h,&n)) return Check::Unreadable;
    return n.QuadPart > 32768 ? Check::Present : Check::Damaged;
}
inline bool sourceComplete(const Str& root, bool efi) {
    Str loader = efi ? L"Windows\\System32\\winload.efi" : L"Windows\\System32\\winload.exe";
    Str tpl = L"Windows\\System32\\config\\BCD-Template";
    Str sys = L"Windows\\System32\\config\\SYSTEM";
    Str mgr = efi ? L"Windows\\Boot\\EFI\\bootmgfw.efi" : L"Windows\\Boot\\PCAT\\bootmgr";
    return plainPath(root,loader) && plainPath(root,tpl) && plainPath(root,sys) && plainPath(root,mgr) &&
           file(root+sys) && header(root+tpl,true)==Check::Present && header(root+loader,false)==Check::Present &&
           (efi ? header(root+mgr,false)==Check::Present : file(root+mgr));
}
inline Str guid(const GUID& g) {
    static const GUID empty{};
    if (IsEqualGUID(g,empty)) return L"";
    wchar_t s[40]{};
    swprintf_s(s,L"%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",g.Data1,g.Data2,g.Data3,
        g.Data4[0],g.Data4[1],g.Data4[2],g.Data4[3],g.Data4[4],g.Data4[5],g.Data4[6],g.Data4[7]);
    return s;
}
inline Str device(unsigned d, unsigned p) {
    return L"\\Device\\Harddisk" + to_wstring(d) + L"\\Partition" + to_wstring(p);
}
inline Str drivePath(const Str& letter) { return L"\\\\.\\" + letter; }
inline bool extent(const Str& path, DISK_EXTENT& out) {
    Handle h(CreateFileW(path.c_str(),0,share,nullptr,OPEN_EXISTING,0,nullptr));
    VOLUME_DISK_EXTENTS ext{};
    DWORD n = 0;
    if (!h) return false;
    if (DeviceIoControl(h.h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,nullptr,0,&ext,sizeof ext,&n,nullptr)) {
        if (ext.NumberOfDiskExtents!=1 || n<sizeof ext) return false;
        out=ext.Extents[0]; return true;
    }
    // Some PE storage drivers expose only the partition device for an ESP.
    // Never substitute a single partition for a spanned volume.
    DWORD reason=GetLastError();
    if (reason!=ERROR_INVALID_FUNCTION && reason!=ERROR_NOT_SUPPORTED && reason!=ERROR_INVALID_PARAMETER) return false;
    STORAGE_DEVICE_NUMBER num{};
    PARTITION_INFORMATION_EX info{};
    if (!DeviceIoControl(h.h,IOCTL_STORAGE_GET_DEVICE_NUMBER,nullptr,0,&num,sizeof num,&n,nullptr) ||
        n<sizeof num || num.DeviceType!=FILE_DEVICE_DISK || !num.PartitionNumber ||
        !DeviceIoControl(h.h,IOCTL_DISK_GET_PARTITION_INFO_EX,nullptr,0,&info,sizeof info,&n,nullptr) ||
        n<sizeof info || info.PartitionNumber!=num.PartitionNumber || info.PartitionStyle!=PARTITION_STYLE_GPT ||
        guid(info.Gpt.PartitionType)!=EspType) return false;
    out.DiskNumber=num.DeviceNumber;
    out.StartingOffset=info.StartingOffset;
    out.ExtentLength=info.PartitionLength;
    return true;
}
inline bool matches(const DISK_EXTENT& x, const Disk& d, const Part& p) {
    return d.number == x.DiskNumber && p.offset == (U64)x.StartingOffset.QuadPart &&
           p.bytes == (U64)x.ExtentLength.QuadPart;
}
inline bool sameDrive(const Str& letter, const Disk& d, const Part& p) {
    DISK_EXTENT x{};
    return letter.size()==2 && letter[0]>=L'A' && letter[0]<=L'Z' && letter[1]==L':' &&
           extent(drivePath(letter),x) && matches(x,d,p);
}
struct Volume { DISK_EXTENT where{}; Str root, letter; };
inline std::vector<Volume> volumes() {
    std::vector<Volume> out;
    DWORD mask = GetLogicalDrives();
    for (int i=0;i<26;++i) if (mask & (1u<<i)) {
        Volume v;
        v.letter = Str(1,wchar_t('A'+i))+L":";
        v.root = v.letter+L"\\";
        if (GetDriveTypeW(v.root.c_str()) != DRIVE_FIXED) continue;
        wchar_t nt[1024]{};
        if (!QueryDosDeviceW(v.letter.c_str(),nt,1024) || Str(nt).rfind(L"\\Device\\",0)!=0) continue;
        if (extent(drivePath(v.letter),v.where)) out.push_back(v);
    }
    wchar_t name[128]{};
    HANDLE h = FindFirstVolumeW(name,128);
    if (h!=INVALID_HANDLE_VALUE) {
        do {
            Volume v; v.root = name;
            if (!v.root.empty() && extent(v.root.substr(0,v.root.size()-1),v.where)) out.push_back(v);
        } while (FindNextVolumeW(h,name,128));
        FindVolumeClose(h);
    }
    return out;
}
inline void bootReadError(Disk& d,Part& p,DWORD code) {
    if (p.esp && p.fs==L"FAT32" && (code==ERROR_DISK_CORRUPT || code==ERROR_FILE_CORRUPT))
        p.espVolume=EspVolume::Corrupt;
    else recordIO(d,code);
    p.issue=code?L"引导目录无法安全读取  "+errorText(code):L"引导目录异常或含重解析点";
}
inline bool tryEspRoot(const Part& p, DWORD code) {
    return p.esp && p.mapped && !p.root.empty() && p.letter.empty() &&
        (code==ERROR_INVALID_NAME || code==ERROR_PATH_NOT_FOUND || code==ERROR_INVALID_PARAMETER ||
         code==ERROR_INVALID_FUNCTION || code==ERROR_BAD_PATHNAME);
}
inline DWORD volumeInfo(const Part& p,DWORD& flags,wchar_t (&fs)[64]) {
    if (GetVolumeInformationW(p.root.c_str(),nullptr,0,nullptr,nullptr,&flags,fs,64)) return ERROR_SUCCESS;
    DWORD code=GetLastError();
    if (!tryEspRoot(p,code)) return code;
    Handle h(CreateFileW(p.root.c_str(),FILE_READ_ATTRIBUTES,share,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!h || !GetVolumeInformationByHandleW(h.h,nullptr,0,nullptr,nullptr,&flags,fs,64)) return GetLastError();
    return ERROR_SUCCESS;
}
inline void inspectVolume(Disk& d, Part& p, const std::vector<Volume>& all) {
    for (auto& v : all) if (matches(v.where,d,p)) {
        p.mapped = true; p.root = v.root; p.letter = v.letter; break;
    }
    if (!p.mapped) {
        Str path = L"\\\\?\\GLOBALROOT" + device(d.number,p.number);
        DISK_EXTENT x{};
        p.mapped = extent(path,x) && matches(x,d,p);
        if (p.mapped) p.root = path + L"\\";
    }
    if (!p.mapped) { p.issue=L"卷未挂载或范围无法确认"; return; }
    DWORD flags = 0;
    wchar_t fs[64]{};
    if (DWORD code=volumeInfo(p,flags,fs)) {
        if (p.esp) p.espVolume=espError(code);
        if (p.espVolume==EspVolume::Unknown) recordIO(d,code);
        p.issue = L"无法读取卷  " + errorText(code); return;
    }
    p.fs=upper(fs);
    p.readOnly = p.readOnly || (flags & FILE_READ_ONLY_VOLUME);
    if (p.esp && p.fs==L"RAW") { p.espVolume=EspVolume::Raw; return; }
    ULARGE_INTEGER freeBytes{};
    if (GetDiskFreeSpaceExW(p.root.c_str(),&freeBytes,nullptr,nullptr)) p.free=freeBytes.QuadPart;
    else {
        DWORD code=GetLastError();
        if (p.esp && p.fs==L"FAT32") p.espVolume=espError(code);
        if (p.espVolume==EspVolume::Unknown) recordIO(d,code);
        p.issue=L"可用空间未知  "+errorText(code);
        if (d.fault || p.espVolume!=EspVolume::Unknown) return;
    }
    if (p.data && p.fs==L"NTFS" && plainPath(p.root,L"Windows\\System32")) {
        p.os = file(p.root+L"Windows\\System32\\ntoskrnl.exe") ||
               file(p.root+L"Windows\\System32\\winload.efi") || file(p.root+L"Windows\\System32\\winload.exe");
        if (p.os) p.sourceOK = sourceComplete(p.root,d.efi());
    }
    if (d.boot(p)) {
        Str bcd = bootDir(d.efi())+L"\\BCD";
        for (auto& path : {bcd,managerFile(d.efi()),d.efi()?Str(L"EFI\\Boot"):Str(L"Boot")}) {
            DWORD code=0;
            if (!plainPath(p.root,path,&code)) { bootReadError(d,p,code); return; }
        }
        DWORD code=0;
        p.manager=checkManager(p.root,d.efi(),&code);
        if (p.manager==Check::Unreadable) { bootReadError(d,p,code); return; }
        p.bcd=header(p.root+bcd,true,&code);
        if (p.bcd==Check::Unreadable) bootReadError(d,p,code);
    }
}
inline bool internalBus(STORAGE_BUS_TYPE bus) {
    return bus==BusTypeAta || bus==BusTypeSata || bus==BusTypeNvme || bus==BusTypeSas ||
           bus==BusTypeRAID || bus==BusTypeScsi || bus==BusTypeMmc || bus==BusTypeUfs;
}
inline void diskInfo(HANDLE h, Disk& d) {
    DWORD n=0;
    STORAGE_PROPERTY_QUERY q{};
    q.PropertyId=StorageDeviceProperty;
    q.QueryType=PropertyStandardQuery;
    alignas(STORAGE_DEVICE_DESCRIPTOR) BYTE buf[4096]{};
    if (DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,buf,sizeof buf,&n,nullptr)
        && n>=sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
        auto& desc=*reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buf);
        d.internal = !desc.RemovableMedia && internalBus(desc.BusType);
        if (desc.ProductIdOffset && desc.ProductIdOffset < n) {
            for (DWORD i=desc.ProductIdOffset;i<n && buf[i] && d.model.size()<48;i++)
                if (buf[i]>=32 && buf[i]<=126) d.model+=wchar_t(buf[i]);
            while (!d.model.empty() && d.model.back()==L' ') d.model.pop_back();
        }
    }
    GET_LENGTH_INFORMATION length{};
    if (DeviceIoControl(h,IOCTL_DISK_GET_LENGTH_INFO,nullptr,0,&length,sizeof length,&n,nullptr))
        d.bytes=length.Length.QuadPart;
    DISK_GEOMETRY geometry{};
    if (DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_GEOMETRY,nullptr,0,&geometry,sizeof geometry,&n,nullptr))
        d.sector=geometry.BytesPerSector;
    d.writable = DeviceIoControl(h,IOCTL_DISK_IS_WRITABLE,nullptr,0,nullptr,0,&n,nullptr)!=0;
    STORAGE_PREDICT_FAILURE prediction{};
    if (DeviceIoControl(h,IOCTL_STORAGE_PREDICT_FAILURE,nullptr,0,&prediction,sizeof prediction,&n,nullptr) && n>=sizeof(DWORD)) {
        d.fault = prediction.PredictFailure!=0;
        d.health = d.fault ? L"硬件预测故障" : L"未收到故障预警";
    }
}
inline void parseLayout(Disk& d,const DRIVE_LAYOUT_INFORMATION_EX& layout,DWORD n) {
    if (n < offsetof(DRIVE_LAYOUT_INFORMATION_EX,PartitionEntry) ||
        offsetof(DRIVE_LAYOUT_INFORMATION_EX,PartitionEntry) + sizeof(PARTITION_INFORMATION_EX)*layout.PartitionCount > n) {
        d.issue=L"分区表长度异常"; return;
    }
    if (layout.PartitionStyle==PARTITION_STYLE_GPT) {
        d.style=Style::GPT; d.id=guid(layout.Gpt.DiskId);
        d.usableStart=layout.Gpt.StartingUsableOffset.QuadPart;
        d.usableEnd=d.usableStart+layout.Gpt.UsableLength.QuadPart;
        d.maxPartitions=layout.Gpt.MaxPartitionCount;
        if (d.maxPartitions && (!d.usableStart || d.usableStart>=d.usableEnd || d.usableEnd>d.bytes ||
            d.maxPartitions<layout.PartitionCount)) d.issue=L"GPT 可用范围或分区数量异常";
    } else if (layout.PartitionStyle==PARTITION_STYLE_MBR) {
        d.style=Style::MBR; if (layout.Mbr.Signature) d.id=to_wstring(layout.Mbr.Signature);
    } else { d.issue=L"无法识别分区表"; return; }
    if (!d.bytes || d.id.empty()) d.issue=L"磁盘标识或容量不完整";
    for (DWORD i=0;i<layout.PartitionCount;++i) {
        const auto& a=layout.PartitionEntry[i];
        if (!a.PartitionLength.QuadPart) continue;
        if (!a.PartitionNumber) {
            if (d.efi()) d.issue=L"GPT 分区编号无法确认";
            continue;
        }
        Part p;
        p.number=a.PartitionNumber; p.offset=a.StartingOffset.QuadPart; p.bytes=a.PartitionLength.QuadPart;
        if (!p.offset || p.offset>d.bytes || p.bytes>d.bytes-p.offset || DWORD(a.PartitionStyle)!=layout.PartitionStyle ||
            (d.efi() && d.maxPartitions && (p.offset<d.usableStart || p.offset+p.bytes>d.usableEnd))) {
            d.issue=L"分区位置异常"; continue;
        }
        if (d.efi()) {
            p.type=guid(a.Gpt.PartitionType);
            p.id=guid(a.Gpt.PartitionId);
            p.esp=p.type==EspType;
            p.data=p.type==DataType;
            p.attributes=a.Gpt.Attributes;
            p.readOnly=(p.attributes & GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY)!=0;
            if (p.id.empty() || p.type.empty()) d.issue=L"GPT 分区标识缺失";
        } else {
            p.primary=i<4;
            p.active=a.Mbr.BootIndicator!=0;
            p.data=a.Mbr.PartitionType==0x07;
            p.id=to_wstring(a.Mbr.PartitionType);
            p.type=p.id;
        }
        for (const auto& prev : d.parts) {
            if (p.number==prev.number || (d.efi() && p.id==prev.id)) d.issue=L"分区编号或标识重复";
            if ((d.efi() || (p.data && prev.data)) && p.offset<prev.offset+prev.bytes && prev.offset<p.offset+p.bytes)
                d.issue=L"检测到重叠分区，请先检查分区表。";
        }
        d.parts.push_back(p);
    }
}
inline Str physicalPath(unsigned number) { return L"\\\\.\\PhysicalDrive"+to_wstring(number); }
inline Disk readPhysical(HANDLE h,unsigned number) {
    Disk d; d.number=number;
    if (!h || h==INVALID_HANDLE_VALUE) {
        DWORD code=GetLastError(); recordIO(d,code);
        d.issue = L"无法打开磁盘  "+errorText(code); return d;
    }
    diskInfo(h,d);
    if (d.fault) return d;
    DWORD n=0;
    std::vector<BYTE> buffer(1024*256);
    if (!DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_LAYOUT_EX,nullptr,0,buffer.data(),(DWORD)buffer.size(),&n,nullptr)) {
        DWORD code=GetLastError(); recordIO(d,code);
        d.issue = L"无法读取分区表  "+errorText(code); return d;
    }
    parseLayout(d,*reinterpret_cast<DRIVE_LAYOUT_INFORMATION_EX*>(buffer.data()),n);
    return d;
}
inline Disk physical(unsigned number) {
    Handle h(CreateFileW(physicalPath(number).c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,0,nullptr));
    return readPhysical(h.h,number);
}
inline bool unchanged(const Disk& before,const Disk& after) {
    if (before.id!=after.id || before.number!=after.number || before.style!=after.style ||
        before.model!=after.model || before.bytes!=after.bytes || before.sector!=after.sector ||
        before.usableStart!=after.usableStart || before.usableEnd!=after.usableEnd || before.maxPartitions!=after.maxPartitions ||
        before.parts.size()!=after.parts.size() ||
        !after.issue.empty() || !after.internal || !after.writable || after.fault) return false;
    for (size_t i=0;i<after.parts.size();i++) {
        auto& a=before.parts[i]; auto& b=after.parts[i];
        if (a.number!=b.number || a.id!=b.id || a.type!=b.type || a.attributes!=b.attributes ||
            a.offset!=b.offset || a.bytes!=b.bytes ||
            a.esp!=b.esp || a.data!=b.data || a.active!=b.active || a.primary!=b.primary ||
            (b.readOnly && !a.readOnly)) return false;
    }
    return true;
}
inline Scan scan() {
    Scan s; s.admin=elevated(); s.pe=inPE();
    FIRMWARE_TYPE fw=FirmwareTypeUnknown;
    if (GetFirmwareType(&fw)) {
        if (fw==FirmwareTypeUefi) s.firmware=L"UEFI";
        if (fw==FirmwareTypeBios) s.firmware=L"BIOS";
    }
    s.tools=file(systemFile(L"bcdboot.exe")) && file(systemFile(L"bcdedit.exe"));
    s.formatTool=file(systemFile(L"vds.exe")) && file(systemFile(L"vdsldr.exe"));
    if (!s.admin) { s.note=L"请使用管理员权限检测分区。"; return s; }
    for (unsigned i=0;i<256;i++) {
        wchar_t path[1024]{};
        if (QueryDosDeviceW((L"PhysicalDrive"+to_wstring(i)).c_str(),path,1024))
            s.disks.push_back(physical(i));
    }
    for (auto& d:s.disks) for (auto& other:s.disks)
        if (d.number!=other.number && !d.id.empty() && d.id==other.id && d.style==other.style)
            d.issue=L"检测到重复的磁盘标识，请断开克隆盘再检测。";
    for (auto& d:s.disks) if (d.fault) {
        s.note=d.name()+L" 报告硬件故障。请优先保护数据，暂停操作并联系技术人员。";
        return s;
    }
    auto all=volumes();
    for (auto& d:s.disks) if (d.issue.empty()) for (auto& p:d.parts) {
        if (p.data || d.boot(p)) inspectVolume(d,p,all);
        if (d.fault) {
            s.note=d.name()+L" 读取异常。请暂停修复，先保全数据并检查硬盘及其连接。";
            return s;
        }
    }
    if (s.disks.empty()) s.note=L"未发现物理磁盘。请检查硬盘连接，加载对应的 RAID / VMD 存储驱动。";
    else if (plans(s).empty()) s.note=L"未识别到 Windows。请检查硬盘、盘符、存储驱动及 BitLocker 解锁状态。";
    return s;
}
} // namespace bf

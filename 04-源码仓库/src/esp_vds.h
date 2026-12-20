#pragma once
#include "esp_image.h"
#include <objbase.h>
#include <initguid.h>
#include <vds.h>
#include <vdserr.h>
#include <wrl/client.h>

namespace bf {
using Microsoft::WRL::ComPtr;
inline Str hresultText(HRESULT hr) {
    wchar_t code[16]{};
    swprintf_s(code,L"0x%08lX",static_cast<unsigned long>(hr));
    return code;
}
// No retry on generic failures, device errors, denied access or lost
// contact with the provider. Only the format call can supply this code.
inline bool mayReplaceAfterFormat(HRESULT code) {
    return code==VDS_E_CANT_QUICK_FORMAT || code==VDS_E_VOLUME_TOO_SMALL ||
        code==VDS_E_CLUSTER_SIZE_TOO_BIG || code==VDS_E_CLUSTER_SIZE_TOO_SMALL ||
        code==HRESULT_FROM_WIN32(ERROR_UNRECOGNIZED_VOLUME) ||
        code==HRESULT_FROM_WIN32(ERROR_FILE_CORRUPT);
}
struct ComSession {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~ComSession(){ if (SUCCEEDED(hr)) CoUninitialize(); }
    ComSession()=default;
    ComSession(const ComSession&)=delete;
    ComSession& operator=(const ComSession&)=delete;
};
struct VdsProperties {
    VDS_DISK_PROP prop{};
    ~VdsProperties() {
        CoTaskMemFree(prop.pwszDiskAddress);
        CoTaskMemFree(prop.pwszName);
        CoTaskMemFree(prop.pwszFriendlyName);
        CoTaskMemFree(prop.pwszAdaptorName);
        CoTaskMemFree(prop.pwszDevicePath);
    }
};
inline bool vdsDiskMatch(const Disk& disk,const VDS_DISK_PROP& v) {
    constexpr ULONG blocked=VDS_DF_CLUSTERED|VDS_DF_DYNAMIC|VDS_DF_CURRENT_READ_ONLY|VDS_DF_READ_ONLY|
        VDS_DF_HOTSPARE|VDS_DF_BOOT_DISK|VDS_DF_SYSTEM_DISK|VDS_DF_PAGEFILE_DISK|VDS_DF_CRASHDUMP_DISK;
    if (!disk.efi() || disk.id.empty() || v.PartitionStyle!=VDS_PST_GPT || guid(v.DiskGuid)!=disk.id ||
        v.status!=VDS_DS_ONLINE || v.health!=VDS_H_HEALTHY || (v.ulFlags&blocked) ||
        v.ullSize!=disk.bytes || v.ulBytesPerSector!=disk.sector || !v.pwszName) return false;
    Str name=upper(v.pwszName);
    return name==upper(physicalPath(disk.number)) || name==L"\\\\?\\PHYSICALDRIVE"+to_wstring(disk.number);
}
inline bool vdsPartMatch(const Part& p,const VDS_PARTITION_PROP& v) {
    if (v.PartitionStyle!=VDS_PST_GPT || v.ullOffset!=p.offset || v.ullSize!=p.bytes ||
        !p.number || v.ulPartitionNumber!=p.number || (v.ulFlags&VDS_PTF_SYSTEM)) return false;
    return guid(v.Gpt.partitionType)==p.type && !p.id.empty() && guid(v.Gpt.partitionId)==p.id &&
        v.Gpt.attributes==p.attributes && !(p.attributes&GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY);
}
inline bool safeShrinkVolume(const VDS_VOLUME_PROP& v,const Part& src) {
    constexpr ULONG blocked=VDS_VF_SYSTEM_VOLUME|VDS_VF_BOOT_VOLUME|VDS_VF_READONLY|VDS_VF_HIDDEN|
        VDS_VF_PAGEFILE|VDS_VF_HIBERNATION|VDS_VF_CRASHDUMP|VDS_VF_FORMATTING|VDS_VF_SHADOW_COPY|
        VDS_VF_FVE_ENABLED|VDS_VF_DIRTY|VDS_VF_BACKS_BOOT_VOLUME|VDS_VF_BACKED_BY_WIM_IMAGE;
    return v.type==VDS_VT_SIMPLE && v.status==VDS_VS_ONLINE && v.health==VDS_H_HEALTHY &&
        v.TransitionState==VDS_TS_STABLE && (v.ulFlags&VDS_VF_CAN_SHRINK) && !(v.ulFlags&blocked) &&
        v.ullSize==src.bytes;
}
inline bool freeExtentCovers(const VDS_DISK_EXTENT& e,U64 offset,U64 bytes) {
    return e.type==VDS_DET_FREE && offset>=e.ullOffset && bytes && e.ullSize>=bytes &&
        offset-e.ullOffset<=e.ullSize-bytes;
}
struct Extents {
    VDS_DISK_EXTENT* records=nullptr;
    LONG count=0;
    ~Extents(){CoTaskMemFree(records);}
    bool read(IVdsDisk* disk) {
        return disk && SUCCEEDED(disk->QueryExtents(&records,&count)) && records && count>0;
    }
};
template<class T>
inline HRESULT nextObject(IEnumVdsObject* items, ComPtr<T>& out) {
    ComPtr<IUnknown> obj;
    ULONG count=0;
    HRESULT hr=items->Next(1,obj.GetAddressOf(),&count);
    if (FAILED(hr) || !count) return FAILED(hr)?hr:S_FALSE;
    if (!obj) return E_UNEXPECTED;
    return obj.As(&out);
}
class EspFormatter {
    ComSession com;
    ComPtr<IVdsService> service;
    ComPtr<IVdsDisk> selected;
    ComPtr<IVdsAdvancedDisk> advanced;
    ComPtr<IVdsCreatePartitionEx> creator;
    GUID createdId{};
    HRESULT formatFailure=E_PENDING;
    HRESULT identify(const Plan& plan) {
        if (FAILED(com.hr)) return com.hr;
        HRESULT security=CoInitializeSecurity(nullptr,-1,nullptr,nullptr,RPC_C_AUTHN_LEVEL_CONNECT,
            RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE,nullptr);
        if (FAILED(security) && security!=RPC_E_TOO_LATE) return security;
        ComPtr<IVdsServiceLoader> loader;
        HRESULT hr=CoCreateInstance(CLSID_VdsLoader,nullptr,CLSCTX_LOCAL_SERVER,IID_PPV_ARGS(&loader));
        if (FAILED(hr)) return hr;
        hr=loader->LoadService(nullptr,&service);
        if (FAILED(hr)) return hr;
        hr=service->WaitForServiceReady();
        if (FAILED(hr)) return hr;
        ComPtr<IEnumVdsObject> providers;
        hr=service->QueryProviders(VDS_QUERY_SOFTWARE_PROVIDERS,&providers);
        if (FAILED(hr)) return hr;
        ComPtr<IVdsSwProvider> provider;
        while ((hr=nextObject(providers.Get(),provider))==S_OK) {
            ComPtr<IEnumVdsObject> packs;
            hr=provider->QueryPacks(&packs);
            if (FAILED(hr)) return hr;
            ComPtr<IVdsPack> pack;
            while ((hr=nextObject(packs.Get(),pack))==S_OK) {
                ComPtr<IEnumVdsObject> disks;
                hr=pack->QueryDisks(&disks);
                if (FAILED(hr)) return hr;
                ComPtr<IVdsDisk> disk;
                while ((hr=nextObject(disks.Get(),disk))==S_OK) {
                    VdsProperties info;
                    if (FAILED(disk->GetProperties(&info.prop))) continue;
                    if (!vdsDiskMatch(plan.disk,info.prop)) continue;
                    if (selected) return HRESULT_FROM_WIN32(ERROR_DUP_NAME);
                    selected=disk;
                }
                if (FAILED(hr)) return hr;
            }
            if (FAILED(hr)) return hr;
        }
        if (FAILED(hr)) return hr;
        if (!selected) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        return selected.As(&advanced);
    }
    Str waitFor(IVdsAsync* job,Str name,HRESULT* terminal=nullptr) const {
        if (!job) return name+L"未返回任务信息。";
        VDS_ASYNC_OUTPUT output{};
        HRESULT completed=E_FAIL;
        HRESULT hr=job->Wait(&completed,&output);
        if (terminal && hr==S_OK && FAILED(completed)) *terminal=completed;
        if (hr!=S_OK || completed!=S_OK)
            return name+L"结果未确认，停止后续写入  "+hresultText(hr!=S_OK?hr:completed);
        return L"";
    }
    Str confirmSource(const Plan& plan) const {
        VdsProperties info;
        VDS_PARTITION_PROP windows{};
        if (!selected || !advanced || FAILED(selected->GetProperties(&info.prop)) ||
            !vdsDiskMatch(plan.disk,info.prop) || !unchanged(plan.disk,physical(plan.disk.number)) ||
            !sameDrive(plan.src.letter,plan.disk,plan.src) || !inPE() || !elevated() || !uefiMode())
            return L"目标盘、Windows 卷或运行环境已变化，停止操作。";
        if (FAILED(advanced->GetPartitionProperties(plan.src.offset,&windows)) || !vdsPartMatch(plan.src,windows))
            return L"VDS 无法复核 Windows 分区的标识、位置或大小。";
        if (plan.replacing()) {
            VDS_PARTITION_PROP old{};
            if (!hasOldEsp(plan.disk,plan.oldEsp) ||
                advanced->GetPartitionProperties(plan.oldEsp.offset,&old)!=S_OK || !vdsPartMatch(plan.oldEsp,old))
                return L"VDS 无法复核旧 ESP，已停止。";
        }
        return L"";
    }
    Str checkShrink(const Plan& plan,ComPtr<IVdsVolumeShrink>& resize) const {
        if (!plan.shrink() || !validCreation(plan)) return L"未授权压缩 Windows 分区。";
        Str err=confirmSource(plan);
        if (!err.empty()) return err;
        auto& src=plan.src;
        Extents ext;
        if (!ext.read(selected.Get())) return L"无法核对 Windows 卷范围。";
        int matches=0;
        GUID volumeId{};
        for (LONG i=0;i<ext.count;++i) {
            auto& x=ext.records[i];
            if (x.type==VDS_DET_DATA && x.ullOffset==src.offset && x.ullSize==src.bytes) {
                volumeId=x.volumeId; ++matches;
            }
        }
        if (matches!=1 || guid(volumeId).empty()) return L"Windows 卷并非单独的基本分区。";
        ComPtr<IUnknown> obj;
        ComPtr<IVdsVolume> volume;
        if (FAILED(service->GetObject(volumeId,VDS_OT_VOLUME,&obj)) || !obj || FAILED(obj.As(&volume)))
            return L"无法定位待压缩的 NTFS 卷。";
        VDS_VOLUME_PROP vp{};
        if (FAILED(volume->GetProperties(&vp))) return L"无法核对 NTFS 卷状态。";
        CoTaskMemFree(vp.pwszName);
        if (!IsEqualGUID(vp.id,volumeId) || !safeShrinkVolume(vp,src))
            return L"卷可能已加密、正在使用或不可压缩。请保存报告，当前不会调整分区。";
        Handle h(CreateFileW(drivePath(src.letter).c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,0,nullptr));
        DWORD flags=0,n=0;
        if (!h || !DeviceIoControl(h.h,FSCTL_IS_VOLUME_DIRTY,nullptr,0,&flags,sizeof flags,&n,nullptr) ||
            n!=sizeof flags || flags) return L"无法确认 NTFS 卷处于干净状态，已禁止压缩。";
        h.close();
        ULONGLONG available=0;
        if (FAILED(volume.As(&resize)) || FAILED(resize->QueryMaxReclaimableBytes(&available)) || available<NewEspBytes)
            return L"系统未能确认可安全压缩 512 MB，已停止。";
        return L"";
    }
    Str checkFree(const Plan& plan) const {
        if (!validCreation(plan) || plan.shrink()) return L"新分区方案已变化。";
        Str err=confirmSource(plan);
        if (!err.empty()) return err;
        Extents ext;
        if (!ext.read(selected.Get())) return L"未能复查未分配空间。";
        int count=0;
        for (LONG i=0;i<ext.count;++i) if (freeExtentCovers(ext.records[i],plan.dst.offset,plan.dst.bytes)) ++count;
        return count==1 ? L"" : L"系统服务未确认新 EFI 位置为连续未分配空间。";
    }
public:
    Str connect(const Plan& plan) {
        HRESULT hr=identify(plan);
        if (FAILED(hr)) return L"VDS 未能确认目标盘及状态。请检查 PE 的虚拟磁盘服务和硬盘  "+hresultText(hr);
        if (!plan.create()) return confirm(plan);
        if (FAILED(selected.As(&creator)) || FAILED(CoCreateGuid(&createdId)))
            return L"此 PE 不支持新建 GPT 分区。";
        if (!plan.shrink()) return checkFree(plan);
        ComPtr<IVdsVolumeShrink> volume;
        return checkShrink(plan,volume);
    }
    Str confirm(const Plan& plan) const {
        Str err=confirmSource(plan);
        if (!err.empty()) return err;
        VDS_PARTITION_PROP esp{};
        if (!validEspRange(plan) || plan.create() || FAILED(advanced->GetPartitionProperties(plan.dst.offset,&esp)) ||
            !vdsPartMatch(plan.dst,esp)) return L"VDS 无法确认 EFI 分区的标识、位置或大小。";
        return L"";
    }
    Str shrink(const Plan& plan,Result& r) {
        ComPtr<IVdsVolumeShrink> volume;
        Str err=checkShrink(plan,volume);
        if (!err.empty()) return err;
        if (!sameDrive(plan.src.letter,plan.disk,plan.src) || !unchanged(plan.disk,physical(plan.disk.number)))
            return L"准备压缩时磁盘布局发生变化。";
        ComPtr<IVdsAsync> job;
        r.layoutAttempted=true;
        r.log+=L"压缩目标  "+plan.disk.name()+L"  "+plan.src.name()+L"  ·  512 MB\r\n";
        HRESULT hr=volume->Shrink(NewEspBytes,NewEspBytes,&job);
        if (hr!=S_OK) return L"压缩 Windows 分区失败  "+hresultText(hr);
        return waitFor(job.Get(),L"压缩 Windows 分区");
    }
    Str create(const Plan& plan,Result& r) {
        Str err=checkFree(plan);
        if (!err.empty()) return err;
        if (!creator || guid(createdId).empty()) return L"缺少唯一的新分区标识。";
        CREATE_PARTITION_PARAMETERS args{};
        args.style=VDS_PST_GPT;
        args.GptPartInfo.partitionType={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b}};
        args.GptPartInfo.partitionId=createdId;
        wcscpy_s(args.GptPartInfo.name,L"EFI System Partition");
        ComPtr<IVdsAsync> job;
        r.layoutAttempted=true;
        r.log+=L"新建 EFI  "+plan.targetPath()+L"  ·  "+sizeText(plan.dst.bytes)+L"\r\n计划 ID  "+guid(createdId)+L"\r\n";
        HRESULT hr=creator->CreatePartitionEx(plan.dst.offset,plan.dst.bytes,0,&args,&job);
        if (hr!=S_OK) return L"创建 EFI 分区失败  "+hresultText(hr);
        return waitFor(job.Get(),L"创建 EFI 分区");
    }
    Str newId() const { return guid(createdId); }
    HRESULT failedFormat() const { return formatFailure; }
    Str removeOld(const Plan& p,const EspProof& proof,Result& r) {
        if (!p.retiring() || !p.ready || !proof.verifiedNew || !proof.boundTo(p) ||
            !proof.image || proof.newId.empty() || proof.newId!=p.dst.id ||
            p.oldEsp.number==p.dst.number || p.oldEsp.id==p.dst.id || p.oldEsp.offset==p.dst.offset ||
            p.oldEsp.number==p.src.number || p.oldEsp.offset==p.src.offset || p.oldEsp.id==p.src.id ||
            !p.dst.esp || p.dst.fs!=L"FAT32" || p.dst.type!=EspType ||
            p.dst.manager!=Check::Present || p.dst.bcd!=Check::Present)
            return L"缺少本次新 ESP 的验证记录，禁止删除。";
        HRESULT hr=identify(p);
        if (hr!=S_OK) return L"VDS 未能确认旧 ESP 所在磁盘  "+hresultText(hr);
        Str err=confirmSource(p);
        if (!err.empty()) return err;
        VDS_PARTITION_PROP target{};
        if (advanced->GetPartitionProperties(p.dst.offset,&target)!=S_OK || !vdsPartMatch(p.dst,target))
            return L"无法确认要保留的新 ESP。";
        if (!unchanged(p.disk,physical(p.disk.number))) return L"磁盘布局已变化，禁止删除。";
        r.log+=L"已单独两次确认删除旧 ESP  "+p.oldPath()+L"  ID "+p.oldEsp.id+
            L"\r\n保留新 ESP  "+p.targetPath()+L"  ID "+p.dst.id+L"\r\n";
        r.removeAttempted=true;
        // An ESP is a protected GPT type. Never force a dismount of an in-use volume.
        hr=advanced->DeletePartition(p.oldEsp.offset,FALSE,TRUE);
        if (hr!=S_OK) return L"VDS 未确认旧 ESP 删除成功，请核对实际分区布局  "+hresultText(hr);
        return L"";
    }
    // Use the already identified disk object and ESP byte offset. No shell,
    // drive-letter based format, force-dismount, partition removal or resizing.
    Str run(const Plan& plan,Result& r) {
        Str err=confirm(plan);
        if (!err.empty()) return err;
        ComPtr<IVdsAsync> job;
        wchar_t label[]=L"SYSTEM";
        r.formatAttempted=true;
        r.log+=L"开始原位快速格式化为 FAT32  "+plan.targetPath()+L"\r\n";
        const DWORD allocationUnit=plan.disk.sector==4096 || plan.dst.bytes>=512*MB ? 4096 : 512;
        HRESULT hr=advanced->FormatPartition(plan.dst.offset,VDS_FST_FAT32,label,allocationUnit,FALSE,TRUE,FALSE,&job);
        if (FAILED(hr) && !job) formatFailure=hr;
        if (hr!=S_OK) return L"无法开始格式化 ESP，请保存报告  "+hresultText(hr);
        if (!job) return L"VDS 未返回 ESP 格式化任务，请保存报告。";
        err=waitFor(job.Get(),L"EFI 格式化",&formatFailure);
        if (!err.empty()) return err;
        r.formatted=true;
        r.log+=L"VDS 报告快速格式化完成，等待校验 FAT32 与 GPT 标识。\r\n";
        return L"";
    }
};
}

#define BOOTFIX_TEST
#include "main.cpp"
#include <cstdio>
#include <cstdlib>

using namespace bf;
static int passed=0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); std::exit(1); } ++passed; } while(0)
struct Sim {
    int fail=0, writes=0, calls=0, detached=0;
    Str action(int stage) { ++calls; return fail==stage ? L"expected failure" : L""; }
    Str validate(const Plan&) { return action(1); }
    Str attach(const Plan&) { return action(2); }
    Str backup(const Plan&,Result&) { return action(3); }
    Str recheck(const Plan&) { return action(4); }
    Str write(const Plan&,bool,Result&) { ++writes; return action(5); }
    Str verify(const Plan&,Result&) { return action(6); }
    Str detach() { ++detached; return fail==7 ? L"detach failed" : L""; }
};
void renderExample(App& a,const char* path) {
    BITMAPINFO bmi{};
    auto& b=bmi.bmiHeader;
    b.biSize=sizeof b; b.biWidth=width; b.biHeight=-height;
    b.biPlanes=1; b.biBitCount=32; b.biCompression=BI_RGB;
    void* data=nullptr;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bmp=CreateDIBSection(dc,&bmi,DIB_RGB_COLORS,&data,nullptr,0);
    CHECK(dc && bmp && data);
    auto old=SelectObject(dc,bmp);
    Drawing{dc,96}.paint(a.m);
    for (HWND obj=GetWindow(a.win,GW_CHILD);obj;obj=GetWindow(obj,GW_HWNDNEXT)) {
        if (!(GetWindowLongW(obj,GWL_STYLE)&WS_VISIBLE)) continue;
        RECT rc{};
        GetWindowRect(obj,&rc);
        MapWindowPoints(nullptr,a.win,(POINT*)&rc,2);
        int state=SaveDC(dc);
        SetViewportOrgEx(dc,rc.left,rc.top,nullptr);
        IntersectClipRect(dc,0,0,rc.right-rc.left,rc.bottom-rc.top);
        SendMessageW(obj,WM_PRINT,(WPARAM)dc,PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND|PRF_CHILDREN);
        // A hidden combo's WM_PRINT paints only its frame. Exercise the real
        // owner-draw callback for the selected item, as WM_PAINT normally does.
        if (obj==a.get(Select)) {
            DRAWITEMSTRUCT item{};
            item.CtlType=ODT_COMBOBOX; item.CtlID=Select;
            item.itemID=(UINT)SendMessageW(obj,CB_GETCURSEL,0,0);
            item.hDC=dc; item.hwndItem=obj;
            item.rcItem={3,3,rc.right-rc.left-27,rc.bottom-rc.top-3};
            item.itemState=ODS_COMBOBOXEDIT;
            CHECK(SendMessageW(a.win,WM_DRAWITEM,Select,(LPARAM)&item)==TRUE);
        }
        RestoreDC(dc,state);
    }
    GdiFlush();
    BITMAPFILEHEADER h{};
    h.bfType=0x4D42; h.bfOffBits=sizeof h+sizeof b; h.bfSize=h.bfOffBits+width*height*4;
    FILE* f=nullptr;
    CHECK(fopen_s(&f,path,"wb")==0 && f);
    CHECK(fwrite(&h,sizeof h,1,f)==1 && fwrite(&b,sizeof b,1,f)==1 && fwrite(data,width*height*4,1,f)==1);
    fclose(f);
    SelectObject(dc,old); DeleteObject(bmp); DeleteDC(dc);
}
void testViews() {
    // No top-level window is shown. All test interactions use simulated disks.
    App a;
    a.m.demo=true;
    WNDCLASSW wc{}; wc.lpfnWndProc=proc;
    wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"BootFixViewTest";
    CHECK(RegisterClassW(&wc));
    CHECK(CreateWindowExW(0,wc.lpszClassName,L"demo",WS_POPUP,0,0,width,height,nullptr,nullptr,wc.hInstance,&a));
    a.beginScan();
    CHECK(a.m.current() && a.m.current()->ready);
    CHECK(SendMessageW(a.get(Select),CB_GETCURSEL,0,0)==1);
    wchar_t selected[256]{};
    CHECK(SendMessageW(a.get(Select),CB_GETLBTEXT,1,(LPARAM)selected)>0 && Str(selected)==a.m.current()->label());
    CHECK(IsWindowEnabled(a.get(Next)));
    renderExample(a,"build\\demo.bmp");
    CHECK(a.m.current()->rebuild());
    SendMessageW(a.get(Next),BM_CLICK,0,0);
    CHECK(a.m.page==Page::Confirm && !IsWindowEnabled(a.get(Start)));
    renderExample(a,"build\\rebuild-confirm.bmp");
    SendMessageW(a.get(Accept),BM_CLICK,0,0);
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::FinalCheck && !IsWindowEnabled(a.get(Start)));
    renderExample(a,"build\\rebuild-final.bmp");
    SetWindowTextW(a.get(PartitionEntry),L"9");
    CHECK(!IsWindowEnabled(a.get(Start)));
    a.beginRepair(); CHECK(a.m.page==Page::FinalCheck);
    SetWindowTextW(a.get(PartitionEntry),L"1");
    CHECK(IsWindowEnabled(a.get(Start)));
    a.action(Back,BN_CLICKED);
    CHECK(a.m.page==Page::Confirm && !a.m.accepted && !IsWindowEnabled(a.get(Start)));
    SendMessageW(a.get(Accept),BM_CLICK,0,0);
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::FinalCheck && GetWindowTextLengthW(a.get(PartitionEntry))==0);
    SetWindowTextW(a.get(PartitionEntry),L"1");
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::Finish && a.m.result.ok && !a.m.result.attempted && !a.m.result.formatAttempted);
    a.action(Rescan,BN_CLICKED);
    SendMessageW(a.get(Select),CB_SETCURSEL,4,0);
    a.action(Select,CBN_SELCHANGE);
    CHECK(!IsWindowEnabled(a.get(Next)));
    a.action(Next,BN_CLICKED); CHECK(a.m.page==Page::Inspect);
    a.action(Report,BN_CLICKED); CHECK(a.m.page==Page::Report);
    CHECK(GetWindowTextLengthW(a.get(200))>100);
    a.action(Back,BN_CLICKED); CHECK(a.m.page==Page::Inspect);
    a.action(Rescan,BN_CLICKED); CHECK(a.m.selected==0);
    SendMessageW(a.get(Select),CB_SETCURSEL,3,0);
    a.action(Select,CBN_SELCHANGE);
    CHECK(a.m.current() && !a.m.current()->rebuild());
    a.action(Next,BN_CLICKED); CHECK(a.m.page==Page::Confirm);
    CHECK(!IsWindowEnabled(a.get(Start)));
    renderExample(a,"build\\confirm.bmp");
    a.action(Start,BN_CLICKED); CHECK(a.m.page==Page::Confirm);
    SendMessageW(a.get(Accept),BM_CLICK,0,0);
    CHECK(IsWindowEnabled(a.get(Start)));
    SendMessageW(a.get(Fresh),BM_CLICK,0,0);
    CHECK(a.m.fresh && !a.m.accepted && !IsWindowEnabled(a.get(Start)));
    SendMessageW(a.get(Accept),BM_CLICK,0,0);
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::Finish && a.m.result.ok && !a.m.result.attempted);
    a.action(Report,BN_CLICKED); CHECK(a.m.report().find(L"模拟完成")!=Str::npos);
    a.action(Back,BN_CLICKED); CHECK(a.m.page==Page::Finish);
    for (int i:{6,7}) {
        a.action(Rescan,BN_CLICKED);
        SendMessageW(a.get(Select),CB_SETCURSEL,i,0);
        a.action(Select,CBN_SELCHANGE);
        CHECK(a.m.current() && a.m.current()->create() && a.m.current()->shrink()==(i==7));
        a.action(Next,BN_CLICKED);
        CHECK(a.m.page==Page::Confirm);
        renderExample(a,i==6?"build\\new-esp.bmp":"build\\shrink-esp.bmp");
        SendMessageW(a.get(Accept),BM_CLICK,0,0);
        SendMessageW(a.get(Start),BM_CLICK,0,0);
        CHECK(a.m.page==Page::FinalCheck && !IsWindowEnabled(a.get(Start)));
        renderExample(a,i==6?"build\\new-final.bmp":"build\\shrink-final.bmp");
        SetWindowTextW(a.get(PartitionEntry),L"3");
        CHECK(!IsWindowEnabled(a.get(Start)));
        SetWindowTextW(a.get(PartitionEntry),i==6?L"4":L"5");
        CHECK(IsWindowEnabled(a.get(Start)));
        SendMessageW(a.get(Start),BM_CLICK,0,0);
        CHECK(a.m.page==Page::Finish && a.m.result.ok && !a.m.result.layoutAttempted);
    }
    a.action(Rescan,BN_CLICKED);
    CHECK(a.m.current()->label().find(L"【ESP 分区损坏")==0);
    SendMessageW(a.get(Select),CB_SETCURSEL,2,0);
    a.action(Select,CBN_SELCHANGE);
    CHECK(a.m.current()->label().find(L"【ESP 格式化失败")==0);
    CHECK(a.m.current()->source()==L"J:\\Windows");
    renderExample(a,"build\\replace-start.bmp");
    auto enter=[&](int button,const wchar_t* wrong,const wchar_t* correct) {
        a.action(button,BN_CLICKED);
        CHECK(a.m.page==Page::Confirm && !a.m.accepted && !IsWindowEnabled(a.get(Start)));
        if (a.m.current()->retiring()) renderExample(a,"build\\retire-confirm.bmp");
        SendMessageW(a.get(Accept),BM_CLICK,0,0);
        SendMessageW(a.get(Start),BM_CLICK,0,0);
        CHECK(a.m.page==Page::FinalCheck && !IsWindowEnabled(a.get(Start)));
        CHECK(!GetWindowTextLengthW(a.get(PartitionEntry)));
        SetWindowTextW(a.get(PartitionEntry),wrong);
        a.beginRepair();
        CHECK(!IsWindowEnabled(a.get(Start)) && a.m.page==Page::FinalCheck);
        SetWindowTextW(a.get(PartitionEntry),correct);
        CHECK(IsWindowEnabled(a.get(Start)));
        if (a.m.current()->retiring()) renderExample(a,"build\\retire-final.bmp");
    };
    enter(Next,L"6",L"1");
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::Finish && !a.m.result.ok && a.m.result.next && a.m.result.next->shrink());
    renderExample(a,"build\\format-failed.bmp");
    a.action(Report,BN_CLICKED);
    CHECK(a.m.report().find(L"0x8004242A")!=Str::npos);
    a.action(Back,BN_CLICKED);
    enter(Follow,L"1",L"6");
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(a.m.page==Page::Finish && a.m.result.ok && a.m.result.next && validRetirement(*a.m.result.next));
    CHECK(!a.m.result.removed && !a.m.result.removeAttempted);
    renderExample(a,"build\\replace-done.bmp");
    enter(Follow,L"4",L"1");
    a.action(Back,BN_CLICKED);
    CHECK(a.m.page==Page::Confirm && !a.m.accepted && !IsWindowEnabled(a.get(Start)));
    a.action(Back,BN_CLICKED);
    CHECK(a.m.page==Page::Finish && !a.m.followup && !a.m.result.removed);
    enter(Follow,L"3",L"1");
    SendMessageW(a.get(Start),BM_CLICK,0,0);
    CHECK(!a.m.result.next && a.m.page==Page::Finish && a.m.result.ok && a.m.result.removed);
    CHECK(!a.m.result.attempted && !a.m.result.removeAttempted && !a.m.result.layoutAttempted && !a.m.result.formatAttempted);
    CHECK(a.m.report().find(L"0x8004242A")!=Str::npos && a.m.report().find(L"压缩 Windows 512 MB")!=Str::npos);
    CHECK(a.m.report().find(L"Harddisk6\\Partition1")!=Str::npos && a.m.report().find(L"Harddisk6\\Partition4")!=Str::npos);
    renderExample(a,"build\\retire-done.bmp");
    a.action(Rescan,BN_CLICKED);
    CHECK(!a.m.followup && !a.m.result.next && !a.m.accepted);
    DestroyWindow(a.win);
}
struct FakeRebuild {
    int fail=0,completed=0,formats=0,writes=0,cleanup=0;
    Str go(int step) { CHECK(step==++completed); return step==fail?L"stop":L""; }
    Str prepare(const Plan&,Result&){return go(1);}
    Str image(const Plan&,Result&){return go(2);}
    Str create(const Plan&,Result& r){r.layoutAttempted=true;return go(2);}
    Str format(const Plan&,Result& r){
        ++formats; r.formatAttempted=true;
        Str result=go(3); r.formatted=result.empty(); return result;
    }
    Str attachFormatted(const Plan&,Result&){return go(4);}
    Str write(const Plan&,Result&){++writes; return go(5);}
    Str verify(const Plan&,Result&){return go(6);}
    Str detach(){++cleanup;return fail==7?L"cleanup failed":L"";}
};
void testRebuild() {
    auto broken=damagedExample();
    auto p=plans(broken).front();
    Result check;
    CHECK(check.outcome().find(L"未提交")!=Str::npos);
    check.layoutAttempted=true;
    CHECK(check.outcome().find(L"分区布局")!=Str::npos);
    check.formatAttempted=true;
    CHECK(check.outcome().find(L"格式化结果待核实")!=Str::npos);
    check.formatted=true;
    CHECK(check.outcome().find(L"已格式化")!=Str::npos);
    check.ok=true;
    CHECK(check.outcome().find(L"重启验证")!=Str::npos);
    CHECK(p.ready && p.rebuild() && validEspRange(p));
    CHECK(tryEspRoot(p.dst,ERROR_INVALID_NAME) && tryEspRoot(p.dst,ERROR_PATH_NOT_FOUND));
    CHECK(!tryEspRoot(p.src,ERROR_INVALID_NAME) && !tryEspRoot(p.dst,ERROR_ACCESS_DENIED));
    CHECK(!tryEspRoot(p.dst,ERROR_CRC) && !tryEspRoot(p.dst,ERROR_UNRECOGNIZED_VOLUME));
    CHECK(p.targetPath()==L"\\\\?\\GLOBALROOT\\Device\\Harddisk0\\Partition1");
    CHECK(summary(broken,&p).find(L"RAW → FAT32")!=Str::npos);
    CHECK(espError(ERROR_UNRECOGNIZED_VOLUME)==EspVolume::Raw);
    CHECK(espError(ERROR_FILE_CORRUPT)==EspVolume::Corrupt && espError(ERROR_DISK_CORRUPT)==EspVolume::Corrupt);
    for (auto code:{ERROR_ACCESS_DENIED,ERROR_CRC,ERROR_IO_DEVICE,ERROR_WRITE_PROTECT,
                    ERROR_NOT_READY,ERROR_SHARING_VIOLATION,ERROR_INVALID_PARAMETER,ERROR_NOT_SUPPORTED}) {
        CHECK(espError(code)==EspVolume::Unknown);
    }
    for (auto code:{ERROR_FILE_CORRUPT,ERROR_DISK_CORRUPT,ERROR_ACCESS_DENIED,ERROR_CRC,ERROR_IO_DEVICE,ERROR_SUCCESS}) {
        auto d=example().disks.front();
        auto& esp=d.parts.front(); bootReadError(d,esp,code);
        CHECK((esp.espVolume==EspVolume::Corrupt)==(code==ERROR_FILE_CORRUPT || code==ERROR_DISK_CORRUPT));
        CHECK(d.fault==(code==ERROR_CRC || code==ERROR_IO_DEVICE));
    }
    CHECK(!rebuildConsent(p,L"") && !rebuildConsent(p,L"2") && !rebuildConsent(p,L"01"));
    CHECK(rebuildConsent(p,L"1"));
    auto justEnough=broken;
    auto& window=justEnough.disks[0].parts[1];
    window.free=p.dst.bytes+ImageReserve+ManifestReserve;
    CHECK(plans(justEnough)[0].ready);
    window.free-=p.dst.bytes+ManifestReserve;
    CHECK(!plans(justEnough)[0].ready);
    CHECK(plans(justEnough,true)[0].ready && samePlan(p,plans(justEnough,true)[0]));
    --window.free; CHECK(!plans(justEnough,true)[0].ready);
    Scan s=broken;
    s.disks[0].parts[0].espVolume=EspVolume::Corrupt;
    CHECK(plans(s)[0].ready && plans(s)[0].rebuild() && !samePlan(plans(s)[0],p));
    auto reject=[&](auto change){
        auto x=broken;
        auto& d=x.disks.front();
        change(x,d,d.parts[0],d.parts[1]);
        CHECK(!plans(x).front().ready);
    };
    reject([](auto& x,auto&,auto&,auto&){x.pe=false;});
    reject([](auto& x,auto&,auto&,auto&){x.admin=false;});
    reject([](auto& x,auto&,auto&,auto&){x.firmware=L"未知";});
    reject([](auto& x,auto&,auto&,auto&){x.formatTool=false;});
    reject([](auto& x,auto&,auto&,auto&){x.tools=false;});
    reject([](auto&,auto& d,auto&,auto&){d.fault=true;});
    reject([](auto&,auto& d,auto&,auto&){d.writable=false;});
    reject([](auto&,auto& d,auto&,auto&){d.sector=0;});
    reject([](auto&,auto& d,auto&,auto&){d.internal=false;});
    reject([](auto&,auto& d,auto& e,auto&){d.sector=4096;e.bytes=256*MB;});
    reject([](auto&,auto&,auto& e,auto&){e.espVolume=EspVolume::Unknown;});
    reject([](auto&,auto&,auto& e,auto&){e.fs=L"NTFS";});
    reject([](auto&,auto&,auto& e,auto&){e.esp=false;});
    reject([](auto&,auto&,auto& e,auto&){e.id.clear();});
    reject([](auto&,auto&,auto& e,auto&){e.type=DataType;});
    reject([](auto&,auto&,auto& e,auto&){e.mapped=false;});
    reject([](auto&,auto&,auto& e,auto&){e.root.clear();});
    reject([](auto&,auto& d,auto&,auto&){Part other;other.number=4;other.type=L"Other";d.parts.push_back(other);});
    reject([](auto&,auto&,auto& e,auto&){e.readOnly=true;});
    reject([](auto&,auto&,auto& e,auto&){e.bytes=99*MB;});
    reject([](auto&,auto&,auto& e,auto&){e.bytes=MaxEspImage+MB;});
    reject([](auto&,auto&,auto& e,auto&){e.offset++;});
    reject([](auto&,auto&,auto& e,auto& w){w.free=e.bytes+ImageReserve-1;});
    reject([](auto&,auto&,auto& e,auto& w){w.id=e.id;});
    reject([](auto&,auto&,auto& e,auto& w){w.number=e.number;});
    reject([](auto&,auto& d,auto& e,auto&){d.parts.push_back(e);});
    auto swapped=p; swapped.src.offset=p.dst.offset;
    CHECK(!validEspRange(swapped));
    auto fresh=broken;
    auto& b=fresh.disks[0].parts[0];
    b.espVolume=EspVolume::Unknown; b.fs=L"FAT32"; b.issue.clear(); b.free=253*MB;
    b.manager=b.bcd=Check::Missing;
    auto newPlan=plans(fresh)[0];
    CHECK(newPlan.ready && !newPlan.rebuild() && sameAfterFormat(p,newPlan));
    CHECK(!samePlan(p,newPlan));
    CHECK(!rebuildConsent(newPlan,L"1"));
    auto other=newPlan;other.dst.id=L"new"; CHECK(!sameAfterFormat(p,other));
    other=newPlan;other.dst.bcd=Check::Present; CHECK(!sameAfterFormat(p,other));
    other=newPlan;other.disk.parts[1].bytes-=MB; CHECK(!sameAfterFormat(p,other));
    other=newPlan;other.src.letter=L"Z:"; CHECK(!sameAfterFormat(p,other));
    for (int fail=0;fail<=7;++fail) {
        FakeRebuild sim; sim.fail=fail;
        auto r=rebuildEsp(p,true,sim,[](int){});
        CHECK(r.ok==(fail==0));
        CHECK(sim.formats==((fail && fail<=2)?0:1));
        CHECK(sim.writes==((fail && fail<=4)?0:1));
        CHECK(sim.cleanup==1);
        CHECK(!r.attempted || r.formatted);
        CHECK(sim.completed==(fail>0 && fail<7?fail:6));
    }
    FakeRebuild skip;
    CHECK(!rebuildEsp(p,false,skip,[](int){}).ok && !skip.completed);
    CHECK(!rebuildEsp(newPlan,true,skip,[](int){}).ok && !skip.completed);
    Sim keep; CHECK(!repair(p,true,keep,[](int){}).ok && !keep.calls);
}
void testVdsIdentity() {
    auto p=plans(damagedExample())[0];
    VDS_DISK_PROP v{};
    v.PartitionStyle=VDS_PST_GPT; v.DiskGuid.Data1=109;
    v.status=VDS_DS_ONLINE; v.health=VDS_H_HEALTHY;
    v.ullSize=p.disk.bytes; v.ulBytesPerSector=p.disk.sector;
    Str name=physicalPath(p.disk.number); v.pwszName=name.data();
    p.disk.id=guid(v.DiskGuid);
    CHECK(vdsDiskMatch(p.disk,v));
    v.ulFlags=VDS_DF_DYNAMIC; CHECK(!vdsDiskMatch(p.disk,v));
    v.ulFlags=VDS_DF_SYSTEM_DISK; CHECK(!vdsDiskMatch(p.disk,v));
    v.ulFlags=0; v.health=VDS_H_PENDING_FAILURE; CHECK(!vdsDiskMatch(p.disk,v));
    v.health=VDS_H_HEALTHY; v.DiskGuid.Data1=110; CHECK(!vdsDiskMatch(p.disk,v));
    VDS_PARTITION_PROP e{}; e.PartitionStyle=VDS_PST_GPT;
    e.ulPartitionNumber=p.dst.number; e.ullOffset=p.dst.offset; e.ullSize=p.dst.bytes;
    e.Gpt.partitionType={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b}};
    e.Gpt.partitionId.Data1=1;p.dst.id=guid(e.Gpt.partitionId);
    CHECK(vdsPartMatch(p.dst,e));
    e.ulFlags=VDS_PTF_SYSTEM; CHECK(!vdsPartMatch(p.dst,e));
    e.ulFlags=0; e.Gpt.attributes=GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY; CHECK(!vdsPartMatch(p.dst,e));
    e.Gpt.attributes=0; e.ullOffset++; CHECK(!vdsPartMatch(p.dst,e));
    e.ullOffset--; e.Gpt.partitionId.Data1++; CHECK(!vdsPartMatch(p.dst,e));
}
void testCreateEsp() {
    auto s=missingExample(false),tight=missingExample(true);
    auto p=plans(s)[0],shrink=plans(tight)[0];
    CHECK(validCreation(p) && validCreation(shrink));
    CHECK(!p.shrink() && shrink.shrink() && p.dst.bytes==NewEspBytes && p.dst.offset==shrink.dst.offset);
    CHECK(rebuildConsent(p,L"0") && !rebuildConsent(p,L"3") && !rebuildConsent(shrink,L""));
    CHECK(!samePlan(p,shrink) && !sameAfterFormat(p,shrink));
    CHECK(expectedShrink(shrink,p) && !expectedShrink(shrink,shrink));
    auto changed=p;
    changed.disk.parts[0].offset+=MB;
    CHECK(!expectedShrink(shrink,changed));
    changed=p;changed.src.bytes-=MB;
    CHECK(!expectedShrink(shrink,changed));
    auto withEsp=s;
    auto esp=damagedExample().disks.front().parts.front();
    esp.bytes=p.dst.bytes; esp.offset=p.dst.offset; esp.id=L"new-esp"; esp.number=4;
    withEsp.disks[0].parts.push_back(esp);
    auto created=plans(withEsp).front();
    CHECK(expectedCreation(p,created,L"new-esp"));
    CHECK(!expectedCreation(shrink,created,L"new-esp"));
    CHECK(!expectedCreation(p,created,L"wrong-id"));
    auto other=created;
    other.dst.offset-=MB;
    CHECK(!expectedCreation(p,other,L"new-esp"));
    other=created;other.disk.parts.front().bytes-=MB;
    CHECK(!expectedCreation(p,other,L"new-esp"));
    other=created;other.dst.espVolume=EspVolume::Corrupt;
    CHECK(!expectedCreation(p,other,L"new-esp"));
    auto smaller=s;
    smaller.disks[0].parts.back().bytes+=252*MB;
    auto smallPlan=plans(smaller)[0];
    CHECK(smallPlan.ready && !smallPlan.shrink() && smallPlan.dst.bytes==260*MB);
    auto early=tight;
    auto& disk=early.disks.front();
    disk.parts.front().offset+=NewEspBytes;
    disk.parts.back().offset+=NewEspBytes;
    disk.parts.back().bytes-=NewEspBytes;
    auto before=plans(early)[0];
    CHECK(before.ready && !before.shrink() && before.dst.offset==MB);
    auto unsafe=[&](auto change) {
        auto x=tight;
        auto& d=x.disks.front();
        change(x,d,d.parts.front(),d.parts.back());
        auto item=plans(x).front();
        CHECK(!item.ready && !validCreation(item));
    };
    unsafe([](auto&,auto& d,auto&,auto&){d.maxPartitions=2;});
    unsafe([](auto&,auto& d,auto&,auto&){d.usableEnd=d.bytes+512;});
    unsafe([](auto&,auto& d,auto&,auto&){d.usableStart=0;});
    unsafe([](auto&,auto&,auto& a,auto&){a.type=L"unknown";});
    unsafe([](auto&,auto&,auto& a,auto&){a.type=DataType;a.fs=L"RAW";});
    unsafe([](auto&,auto&,auto& a,auto&){a.bytes+=MB;});
    unsafe([](auto&,auto&,auto&,auto& w){w.bytes+=512;});
    unsafe([](auto&,auto&,auto&,auto& w){w.bytes-=512;});
    unsafe([](auto&,auto&,auto&,auto& w){w.free=NewEspBytes;});
    unsafe([](auto& x,auto&,auto&,auto&){x.pe=false;});
    unsafe([](auto& x,auto&,auto&,auto&){x.formatTool=false;});
    unsafe([](auto& x,auto&,auto&,auto&){x.firmware=L"BIOS";});
    VDS_DISK_EXTENT ext{};
    ext.type=VDS_DET_FREE;ext.ullSize=512*MB;ext.ullOffset=MB;
    CHECK(freeExtentCovers(ext,MB,512*MB));
    CHECK(!freeExtentCovers(ext,0,512*MB) && !freeExtentCovers(ext,MB+512,512*MB));
    ext.type=VDS_DET_DATA;CHECK(!freeExtentCovers(ext,MB,512*MB));
    VDS_VOLUME_PROP v{};
    v.type=VDS_VT_SIMPLE;v.status=VDS_VS_ONLINE;v.TransitionState=VDS_TS_STABLE;v.health=VDS_H_HEALTHY;
    v.ullSize=shrink.src.bytes;v.ulFlags=VDS_VF_CAN_SHRINK;
    CHECK(safeShrinkVolume(v,shrink.src));
    for(auto flag:{VDS_VF_FVE_ENABLED,VDS_VF_DIRTY,VDS_VF_SYSTEM_VOLUME,VDS_VF_BOOT_VOLUME,VDS_VF_PAGEFILE,
        VDS_VF_HIBERNATION,VDS_VF_READONLY,VDS_VF_HIDDEN,VDS_VF_SHADOW_COPY}) {
        v.ulFlags=VDS_VF_CAN_SHRINK|flag;
        CHECK(!safeShrinkVolume(v,shrink.src));
    }
    for (auto& requested:{p,shrink}) {
        for (int fail=0;fail<=6;++fail) {
            FakeRebuild sim;sim.fail=fail;
            auto r=rebuildEsp(requested,true,sim,[](int){});
            CHECK(r.ok==!fail);
            CHECK(r.layoutAttempted==(fail!=1));
            CHECK(sim.formats==((fail && fail<=2)?0:1));
            CHECK(sim.writes==((fail && fail<=4)?0:1));
        }
    }
}
struct FakeRetire {
    int fail=0,steps=0,deleted=0;
    Str prepare(const Plan&,Result&) { ++steps; return fail==1?L"validation":L""; }
    Str remove(const Plan&,Result& r) {
        ++steps; ++deleted; r.removeAttempted=true; return fail==2?L"provider":L"";
    }
    Str verify(const Plan&,Result& r) { ++steps; r.removed=fail!=3; return fail==3?L"changed":L""; }
    Str detach() { return fail==4?L"cleanup":L""; }
};
void testManagerTarget() {
    Str path=L"path                    \\EFI\\Microsoft\\Boot\\bootmgfw.efi\r\n";
    Str nt=L"\\Device\\HarddiskVolume13";
    CHECK(managerOnNewEsp(L"device                  partition=Z:\r\n"+path,L"Z:",nt));
    CHECK(managerOnNewEsp(L"device    partition="+nt+L"\r\n"+path,L"Z:",nt));
    CHECK(managerOnNewEsp(L"设备     partition=z:  \r\n"+path,L"Z:",L""));
    CHECK(!managerOnNewEsp(path,L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=Z:\r\n",L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=D:\r\n"+path,L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=Z:2\r\n"+path,L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition="+nt+L"0\r\n"+path,L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=D:\r\ndevice partition=Z:\r\n"+path,L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=Z:\r\n"+path+L"device partition=D:\r\n",L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=Z:\r\npath     \\EFI\\Microsoft\\Boot\\bootmgfw.efi.old",L"Z:",nt));
    CHECK(!managerOnNewEsp(L"device      partition=Z:\r\n"+path,L"",nt));
}
void testReplacement() {
    Scan s=failedExample();
    Plan p=plans(s).front();
    CHECK(p.ready && p.action==Action::RebuildEsp && !p.replacing());
    for (HRESULT h:{E_FAIL,E_ACCESSDENIED,E_PENDING,E_UNEXPECTED,S_OK,S_FALSE,
        HRESULT_FROM_WIN32(ERROR_IO_DEVICE),HRESULT_FROM_WIN32(ERROR_CRC),
        HRESULT_FROM_WIN32(ERROR_DISK_CORRUPT),HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED),
        HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION),HRESULT_FROM_WIN32(ERROR_WRITE_PROTECT),
        HRESULT_FROM_WIN32(ERROR_NOT_READY),VDS_E_FAT32_FORMAT_NOT_SUPPORTED}) {
        CHECK(!replacementCandidate(p,s,h));
    }
    for (auto h:{VDS_E_CANT_QUICK_FORMAT,VDS_E_VOLUME_TOO_SMALL,VDS_E_CLUSTER_SIZE_TOO_BIG,
        VDS_E_CLUSTER_SIZE_TOO_SMALL,HRESULT_FROM_WIN32(ERROR_FILE_CORRUPT),HRESULT_FROM_WIN32(ERROR_UNRECOGNIZED_VOLUME)})
        CHECK(replacementCandidate(p,s,h).has_value());
    auto block=[&](auto change){
        Scan x=s;
        Disk& d=x.disks.front();
        change(x,d,d.parts.front(),d.parts.back());
        CHECK(!replacementCandidate(p,x,VDS_E_CANT_QUICK_FORMAT));
    };
    block([](auto& x,auto&,auto&,auto&){ x.firmware=L"未知"; });
    block([](auto& x,auto&,auto&,auto&){ x.pe=false; });
    block([](auto& x,auto&,auto&,auto&){ x.admin=false; });
    block([](auto&,auto& d,auto&,auto&){ d.fault=true; });
    block([](auto&,auto& d,auto&,auto&){ d.number=0; });
    block([](auto&,auto& d,auto&,auto&){ d.id=L"foreign"; });
    block([](auto&,auto& d,auto&,auto&){ d.maxPartitions=2; });
    block([](auto&,auto& d,auto& e,auto&){ Part copy=e; copy.number=4; copy.id=L"third"; d.parts.push_back(copy); });
    block([](auto&,auto&,auto& e,auto&){ e.id=L"foreign"; });
    block([](auto&,auto&,auto& e,auto&){ e.offset+=512; });
    block([](auto&,auto&,auto& e,auto&){ e.readOnly=true; });
    block([](auto&,auto&,auto& e,auto&){ e.espVolume=EspVolume::Unknown; });
    block([](auto&,auto&,auto& e,auto&){ e.mapped=false; });
    block([](auto&,auto&,auto&,auto& w){ w.free=512*MB; });
    block([](auto&,auto&,auto&,auto& w){ w.id=L"other-os"; });
    block([](auto&,auto&,auto&,auto& w){ w.sourceOK=false; });
    for (bool shrink:{true,false}) {
        auto original=failedExample(shrink);
        auto old=plans(original)[0];
        auto next=replacementCandidate(old,original,VDS_E_CANT_QUICK_FORMAT);
        CHECK(next && next->replacing() && next->shrink()==shrink && validCreation(*next));
        CHECK(next->dst.offset>=old.dst.offset+old.dst.bytes && next->dst.bytes==NewEspBytes);
        CHECK(!replacementCandidate(*next,original,VDS_E_CANT_QUICK_FORMAT));
        CHECK(!samePlan(old,*next));
        EspProof witness;
        witness.source=old; witness.directory=L"synthetic-only";
        CHECK(witness.boundTo(*next));
        auto tampered=*next;
        tampered.oldEsp.id=L"other";
        CHECK(!validCreation(tampered) && !witness.boundTo(tampered));
        tampered=*next; tampered.dst.offset=old.dst.offset;
        CHECK(!validCreation(tampered));
        for (int fail=1;fail<=7;fail++) {
            FakeRebuild ops;ops.fail=fail;
            auto r=rebuildEsp(*next,true,ops,[](int){});
            CHECK(!r.ok && !r.next && !r.removeAttempted && !r.removed);
        }
        auto state=original;
        if (shrink) state.disks.front().parts.back().bytes-=NewEspBytes;
        Plan gap=plans(state,true,&*next).at(0);
        CHECK(!gap.shrink() && gap.create() && gap.ready);
        CHECK(shrink?expectedShrink(*next,gap):samePlan(*next,gap));
        Plan cleanup=demoRetirement(*next);
        CHECK(validRetirement(cleanup) && witness.boundTo(cleanup));
        auto raw=cleanup.dst;
        raw.manager=raw.bcd=Check::Unknown;raw.espVolume=EspVolume::Raw;raw.fs.clear();
        state.disks.front().parts.push_back(raw);
        CHECK(!plans(state).front().ready);
        Plan blank=plans(state,true,&gap).at(0);
        CHECK(expectedCreation(gap,blank,raw.id) && validEspRange(blank));
        CHECK(!expectedCreation(gap,blank,old.dst.id));
        state.disks.front().parts.back()=cleanup.dst;
        auto& written=state.disks.front().parts.back();
        written.manager=written.bcd=Check::Missing;
        Plan formatted=plans(state,true,&blank).at(0);
        CHECK(sameAfterFormat(blank,formatted));
        CHECK(!sameRetirement(cleanup,formatted));
        written.manager=written.bcd=Check::Present;
        CHECK(sameRetirement(cleanup,plans(state,true,&cleanup).at(0)));
        CHECK(!plans(state).front().ready);
        CHECK(!rebuildConsent(cleanup,L"4") && !rebuildConsent(cleanup,L"6") && rebuildConsent(cleanup,L"1"));
        auto wrong=cleanup;
        wrong.dst.id=old.dst.id;
        CHECK(!validRetirement(wrong));
        wrong=cleanup;wrong.oldEsp.number=cleanup.src.number;
        CHECK(!validRetirement(wrong));
        wrong=cleanup;wrong.oldEsp.offset=cleanup.dst.offset;
        CHECK(!validRetirement(wrong));
        wrong=cleanup;wrong.disk.parts.front().bytes+=MB;
        CHECK(!validRetirement(wrong));
        wrong=cleanup;wrong.dst.manager=Check::Missing;
        CHECK(!validRetirement(wrong));
        wrong=cleanup;wrong.dst.bcd=Check::Damaged;
        CHECK(!validRetirement(wrong));
        FakeRetire skipped;
        CHECK(!retireEsp(cleanup,false,skipped,[](int){}).ok && !skipped.steps);
        CHECK(!retireEsp(wrong,true,skipped,[](int){}).ok && !skipped.steps);
        CHECK(!retireEsp(*next,true,skipped,[](int){}).ok && !skipped.steps);
        FakeRebuild forbidden;
        CHECK(!rebuildEsp(cleanup,true,forbidden,[](int){}).ok && !forbidden.completed);
        for (int fail=0;fail<=4;fail++) {
            FakeRetire sim;sim.fail=fail;
            auto result=retireEsp(cleanup,true,sim,[](int){});
            CHECK(result.ok==!fail && !result.next);
            CHECK(sim.deleted==(fail!=1) && result.removeAttempted==(fail!=1));
            CHECK(sim.steps==(fail && fail<4?fail:3));
        }
        CHECK(!expectedRemoval(cleanup,plans(state,true).front()));
        auto& parts=state.disks.front().parts;
        parts.erase(parts.begin());
        Plan after=plans(state,true)[0];
        CHECK(expectedRemoval(cleanup,after));
        after.disk.parts.front().bytes-=MB;
        CHECK(!expectedRemoval(cleanup,after));
    }
}
void testImage(const Str& base) {
    auto make=[&](Str name){
        return CreateFileW((base+name).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    };
    Handle input(make(L"synthetic.bin")),output(make(L"EFI.img")),wrong(make(L"partial.img")),encrypted(make(L"protected.img"));
    CHECK(input && output && wrong && encrypted);
    constexpr DWORD start=4096, bytes=1024*512+4096;
    std::vector<BYTE> data(start+bytes+start,0x78);
    for (size_t i=0;i<bytes;++i) data[start+i]=BYTE(i%251);
    DWORD n=0;
    CHECK(WriteFile(input.h,data.data(),(DWORD)data.size(),&n,nullptr) && n==data.size());
    CHECK(copyAndCheckEsp(input.h,output.h,start,bytes,4096).empty());
    std::vector<BYTE> result(bytes+1);
    LARGE_INTEGER zero{};
    CHECK(SetFilePointerEx(output.h,zero,nullptr,FILE_BEGIN));
    CHECK(ReadFile(output.h,result.data(),bytes+1,&n,nullptr) && n==bytes && !memcmp(result.data(),data.data()+start,bytes));
    CHECK(copyAndCheckEsp(input.h,output.h,start,bytes,4096,true).empty());
    CHECK(!copyAndCheckEsp(input.h,output.h,start,bytes-4096,4096,true).empty());
    CHECK(!copyAndCheckEsp(input.h,output.h,start,bytes,4096).empty());
    CHECK(!copyAndCheckEsp(input.h,wrong.h,start+1,bytes,512).empty());
    CHECK(!copyAndCheckEsp(input.h,wrong.h,start,bytes+start*2,512).empty());
    CHECK(SetFilePointerEx(input.h,zero,nullptr,FILE_BEGIN));
    data[start+bytes-1]^=0xFF;
    CHECK(WriteFile(input.h,data.data(),(DWORD)data.size(),&n,nullptr));
    CHECK(!copyAndCheckEsp(input.h,output.h,start,bytes,4096,true).empty());
    CHECK(SetFilePointerEx(input.h,zero,nullptr,FILE_BEGIN));
    memcpy(data.data()+start+3,"-FVE-FS-",8);
    CHECK(WriteFile(input.h,data.data(),(DWORD)data.size(),&n,nullptr));
    CHECK(!copyAndCheckEsp(input.h,encrypted.h,start,bytes,4096).empty());
}
void testLayout() {
    DRIVE_LAYOUT_INFORMATION_EX layout{};
    layout.PartitionStyle=PARTITION_STYLE_GPT;
    layout.PartitionCount=1;
    layout.Gpt.DiskId.Data1=234;
    auto& p=layout.PartitionEntry[0];
    p.PartitionStyle=PARTITION_STYLE_GPT;
    p.StartingOffset.QuadPart=MB;
    p.PartitionLength.QuadPart=260*MB;
    p.PartitionNumber=1;
    p.Gpt.PartitionType={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b}};
    p.Gpt.PartitionId.Data1=42;
    Disk d; d.bytes=GB; d.internal=d.writable=true;
    parseLayout(d,layout,sizeof layout);
    CHECK(d.issue.empty() && d.parts.size()==1 && d.parts[0].esp && !d.parts[0].data);
    Disk n=d;
    CHECK(unchanged(d,n));
    n.parts.front().offset+=MB; CHECK(!unchanged(d,n));
    n=d; n.fault=true; CHECK(!unchanged(d,n));
    n=d; n.id=L"OTHER"; CHECK(!unchanged(d,n));
    n={}; n.bytes=GB;
    parseLayout(n,layout,8); CHECK(!n.issue.empty());
    n={}; n.bytes=MB;
    parseLayout(n,layout,sizeof layout); CHECK(!n.issue.empty());
    layout.PartitionStyle=PARTITION_STYLE_MBR;
    layout.Mbr.Signature=123;
    p.PartitionStyle=PARTITION_STYLE_MBR;
    p.Mbr.PartitionType=7; p.Mbr.BootIndicator=TRUE;
    n={}; n.bytes=GB;
    parseLayout(n,layout,sizeof layout);
    CHECK(n.issue.empty() && n.parts.size()==1 && n.parts.front().data && n.boot(n.parts.front()));
}
int main() {
    Scan s=example();
    auto list=plans(s);
    CHECK(list.size()==3);
    auto good=list[0], missing=list[1], bios=list[2];
    CHECK(good.ready && good.suspect && good.dst.letter.empty());
    CHECK(!missing.ready && !missing.dst.number);
    CHECK(bios.ready && !bios.suspect && bios.mode()==L"BIOS");
    CHECK(command(good,L"Z:",false)==L"bcdboot.exe D:\\Windows /s Z: /f UEFI");
    CHECK(command(bios,L"F:",true)==L"bcdboot.exe F:\\Windows /s F: /f BIOS /c");
    CHECK(summary(s,&good).find(L"BCD 缺失")!=Str::npos);
    CHECK(correctLoader(L"device partition=D:\r\n path \\Windows\\system32\\winload.efi\r\n osdevice partition=D:\r\n",good));
    CHECK(!correctLoader(L"device partition=E:\r\n path \\Windows\\system32\\winload.efi\r\n osdevice partition=D:\r\n",good));
    CHECK(!correctLoader(L"device partition=D:\r\n path \\Windows\\system32\\winload.exe\r\n osdevice partition=D:\r\n",good));
    CHECK(mediaError(ERROR_CRC) && mediaError(ERROR_IO_DEVICE) && mediaError(ERROR_SECTOR_NOT_FOUND));
    CHECK(!mediaError(ERROR_ACCESS_DENIED) && !mediaError(ERROR_FILE_NOT_FOUND));
    Disk damaged;
    recordIO(damaged,ERROR_CRC);
    CHECK(damaged.fault && damaged.health.find(L"[23]")!=Str::npos);
    auto rejects=[&](auto modify) {
        Scan a=s;
        auto& d=a.disks.front();
        modify(a,d,d.parts[0],d.parts[1]);
        CHECK(!plans(a).front().ready);
    };
    rejects([](auto& a,auto&,auto&,auto&){a.admin=false;});
    rejects([](auto& a,auto&,auto&,auto&){a.pe=false;});
    rejects([](auto& a,auto&,auto&,auto&){a.tools=false;});
    rejects([](auto& a,auto&,auto&,auto&){a.firmware=L"BIOS";});
    rejects([](auto& a,auto&,auto&,auto&){a.disks[1].fault=true;});
    rejects([](auto&,auto&,auto&,auto& w){w.root=L"F:\\";});
    rejects([](auto&,auto& d,auto&,auto&){d.writable=false;});
    rejects([](auto&,auto& d,auto&,auto&){d.internal=false;});
    rejects([](auto&,auto& d,auto&,auto&){d.fault=true;});
    rejects([](auto&,auto& d,auto&,auto&){d.style=Style::Unknown;});
    rejects([](auto&,auto& d,auto&,auto&){d.id.clear();});
    rejects([](auto&,auto& d,auto& e,auto&){d.parts.push_back(e);});
    rejects([](auto&,auto& d,auto&,auto& w){d.parts.push_back(w);});
    rejects([](auto&,auto&,auto& e,auto&){e.esp=false;});
    rejects([](auto&,auto&,auto& e,auto&){e.fs=L"NTFS";});
    rejects([](auto&,auto&,auto& e,auto&){e.readOnly=true;});
    rejects([](auto&,auto&,auto& e,auto&){e.mapped=false;});
    rejects([](auto&,auto&,auto& e,auto&){e.free=31*MB;});
    rejects([](auto&,auto&,auto& e,auto&){e.bcd=Check::Unreadable;});
    rejects([](auto&,auto&,auto& e,auto&){e.manager=Check::Unknown;});
    rejects([](auto&,auto&,auto&,auto& w){w.sourceOK=false;});
    rejects([](auto&,auto&,auto&,auto& w){w.free=127*MB;});
    rejects([](auto&,auto&,auto&,auto& w){w.letter.clear();});
    rejects([](auto&,auto&,auto&,auto& w){w.fs=L"RAW";});
    rejects([](auto&,auto&,auto&,auto& w){w.mapped=false;});
    Scan old=s;
    old.disks[2].parts[0].primary=false;
    CHECK(!plans(old).back().ready);
    old=s; old.disks[2].parts[0].active=false;
    CHECK(!plans(old).back().ready);
    Model m; m.load(s);
    CHECK(m.current()==nullptr);
    s.disks.resize(1); m.load(s);
    CHECK(m.current() && m.current()->ready);
    CHECK(samePlan(good,good));
    auto q=good; q.dst.offset+=MB; CHECK(!samePlan(good,q));
    q=good; q.disk.id=L"other"; CHECK(!samePlan(good,q));
    q=good; q.src.letter=L"C:"; CHECK(!samePlan(good,q));
    q=good; q.dst.bcd=Check::Present; CHECK(!samePlan(good,q));
    q=good; q.dst.id=L"swapped"; CHECK(!samePlan(good,q));
    for (int fail=0;fail<=7;fail++) {
        Sim ops; ops.fail=fail;
        auto r=repair(good,false,ops,[](int){});
        CHECK(r.ok==(fail==0));
        CHECK(ops.writes==((fail>0 && fail<5)?0:1));
        CHECK(ops.calls==(fail==0 || fail==7?6:fail));
        CHECK(ops.detached==1);
    }
    Sim ops;
    CHECK(!repair(missing,true,ops,[](int){}).ok && ops.calls==0);
    auto dt=stamp();
    Str base=L"build\\sample-"+dt+L"\\";
    CHECK(CreateDirectoryW(base.c_str(),nullptr));
    CHECK(CreateDirectoryW((base+L"EFI").c_str(),nullptr));
    CHECK(CreateDirectoryW((base+L"backup").c_str(),nullptr));
    CHECK(saveText(base+L"EFI\\BCD",L"Test data"));
    CHECK(header(base+L"EFI\\BCD",true)==Check::Damaged);
    CHECK(header(base+L"EFI\\no-file",true)==Check::Missing);
    CHECK(!saveText(base+L"EFI\\BCD",L"Do not overwrite"));
    Backup files{base,base+L"backup\\",MB};
    CHECK(files.copy(L"EFI").empty() && files.count==1);
    CHECK(sameBytes(base+L"EFI\\BCD",base+L"backup\\EFI\\BCD"));
    CHECK(!files.copy(L"EFI").empty());
    CHECK(files.copy(L"Boot").empty());
    CHECK(header(L"build\\tests.exe",false)==Check::Present);
    testLayout();
    testRebuild();
    testCreateEsp();
    testVdsIdentity();
    testManagerTarget();
    testReplacement();
    testImage(base);
    testViews();
    std::printf("PASS: %d checks. Synthetic storage only. No boot command executed.\n",passed);
    return 0;
}

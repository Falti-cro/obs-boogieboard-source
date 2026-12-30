#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include "transport.hpp"
#include <chrono>
#include <iomanip>
#include <sstream>
#include <cwctype>
#include <memory>
#include <utility>
namespace {
double clock_ms(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
std::string hex(const unsigned char*p,size_t n){std::ostringstream o;o<<std::hex<<std::setfill('0');for(size_t i=0;i<n;++i){if(i)o<<' ';o<<std::setw(2)<<unsigned(p[i]);}return o.str();}
std::string numhex(unsigned value){std::ostringstream o;o<<"0x"<<std::hex<<value;return o.str();}
struct Device {
 HANDLE h=INVALID_HANDLE_VALUE,event=nullptr;PHIDP_PREPARSED_DATA prep=nullptr;HIDP_CAPS caps{};
 OVERLAPPED ov{};std::vector<uint8_t> bytes;std::vector<HIDP_VALUE_CAPS> values;std::vector<HIDP_BUTTON_CAPS> buttons;
 bool pending=false,live=true,feature5=false;DWORD count=0;uint64_t received=0;std::string kind;
 ~Device(){if(h!=INVALID_HANDLE_VALUE){if(pending){CancelIoEx(h,&ov);DWORD n;GetOverlappedResult(h,&ov,&n,TRUE);}CloseHandle(h);}if(event)CloseHandle(event);if(prep)HidD_FreePreparsedData(prep);}
};
bool matches(std::wstring p,bool usb){for(auto&c:p)c=std::towlower(c);return usb?p.find(L"vid_2914&pid_0100")!=std::wstring::npos:p.find(L"vid&000100f3_pid&0100")!=std::wstring::npos;}
std::string narrow(const wchar_t*p){int n=WideCharToMultiByte(CP_UTF8,0,p,-1,nullptr,0,nullptr,nullptr);if(n<=0)return {};std::string s(size_t(n),0);WideCharToMultiByte(CP_UTF8,0,p,-1,s.data(),n,nullptr,nullptr);s.pop_back();return s;}
bool usage_range(const HIDP_VALUE_CAPS&c,USAGE page,USAGE u){return c.UsagePage==page&&(c.IsRange?(u>=c.Range.UsageMin&&u<=c.Range.UsageMax):u==c.NotRange.Usage);}
bool usage_value(Device&d,USAGE page,USAGE u,double&result){
 for(auto&c:d.values){if(!usage_range(c,page,u)||c.ReportID!=d.bytes[0])continue;ULONG v=0;
 if(HidP_GetUsageValue(HidP_Input,page,c.LinkCollection,u,&v,d.prep,reinterpret_cast<PCHAR>(d.bytes.data()),ULONG(d.bytes.size()))!=HIDP_STATUS_SUCCESS)continue;
 long long value=v;
 if(c.LogicalMin<0&&c.BitSize>0&&c.BitSize<32&&(v&(1u<<(c.BitSize-1))))value=static_cast<long long>(v)-(1LL<<c.BitSize);
 else if(c.LogicalMin<0&&c.BitSize==32)value=static_cast<LONG>(v);
 double range=double(c.LogicalMax)-double(c.LogicalMin);if(range<=0)continue;result=ink::clamp((value-double(c.LogicalMin))/range,0,1);return true;}
 return false;
}
bool tip(Device&d,bool&down){for(auto&c:d.buttons){if(c.UsagePage!=0x0d||c.ReportID!=d.bytes[0])continue;
 if(c.IsRange?(0x42>=c.Range.UsageMin&&0x42<=c.Range.UsageMax):c.NotRange.Usage==0x42){USAGE a[32]{};ULONG n=32;
 if(HidP_GetUsages(HidP_Input,0x0d,c.LinkCollection,a,&n,d.prep,reinterpret_cast<PCHAR>(d.bytes.data()),ULONG(d.bytes.size()))==HIDP_STATUS_SUCCESS){down=std::find(a,a+n,USAGE(0x42))!=a+n;return true;}}}
 // Some digitizer firmware exposes tip as a value instead of a button.
 double v=0;if(usage_value(d,0x0d,0x42,v)){down=v>.5;return true;}return false;
}
bool decode(Device&d,ink::Origin origin,double max_pressure,ink::Sample&sample,uint8_t&flags){
 if(d.caps.UsagePage==0x0d){double x=0,y=0,p=0;bool down=false;if(!usage_value(d,1,0x30,x)||!usage_value(d,1,0x31,y)||!tip(d,down))return false;
 if(!usage_value(d,0x0d,0x30,p))p=down?.5:0;sample={x,y,p,clock_ms(),down,origin};flags=down?1:0;return true;}
 syncproto::Report report{};if(syncproto::windows_hid_report(d.bytes.data(),d.count,origin==ink::Origin::Usb,report)){sample=syncproto::normalize(report,origin,clock_ms(),max_pressure);flags=report.flags;if(d.bytes[0]==3)sample.down=(flags&5)==5;return true;}return false;
}
}
void HidInput::start(bool usb,bool verbose,bool request_capture,double pressure_max,Receive receive,Status status,ConnectionCallback connection){
 stop();stop_=false;
 thread_=std::thread([this,usb,verbose,request_capture,pressure_max,receive=std::move(receive),report_status=std::move(status),connection=std::move(connection)]() mutable {
  reconnect_until_stopped(stop_,retry_,[&](bool quiet_retry,bool&connected){
  auto status=[&](std::string message){if(verbose||!quiet_retry||connected)report_status(std::move(message));};
  ConnectionRun state(connection);
  auto origin=usb?ink::Origin::Usb:ink::Origin::Bluetooth;if(verbose)status(usb?"HID: scanning Sync USB VID_2914 PID_0100":"HID: scanning Sync Bluetooth VID 00F3 PID 0100");
  GUID guid{};HidD_GetHidGuid(&guid);HDEVINFO info=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT);if(info==INVALID_HANDLE_VALUE){status("HID enumeration failed "+std::to_string(GetLastError()));return;}
  std::vector<std::unique_ptr<Device>> devices;size_t matching=0;DWORD last_open_error=0;
  for(DWORD i=0;!stop_;++i){SP_DEVICE_INTERFACE_DATA iface{};iface.cbSize=sizeof(iface);if(!SetupDiEnumDeviceInterfaces(info,nullptr,&guid,i,&iface))break;DWORD needed=0;SetupDiGetDeviceInterfaceDetailW(info,&iface,nullptr,0,&needed,nullptr);if(needed<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))continue;std::vector<uint8_t> detail(needed);auto*data=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail.data());data->cbSize=sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);if(!SetupDiGetDeviceInterfaceDetailW(info,&iface,data,needed,nullptr,nullptr)||!matches(data->DevicePath,usb))continue;
    ++matching;auto d=std::make_unique<Device>();if(verbose)status("HID path "+narrow(data->DevicePath));DWORD access=GENERIC_READ|GENERIC_WRITE;
    d->h=CreateFileW(data->DevicePath,access,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
    if(d->h==INVALID_HANDLE_VALUE){if(verbose)status("HID read/write open failed "+std::to_string(GetLastError())+"; trying read-only");d->h=CreateFileW(data->DevicePath,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);}
    if(d->h==INVALID_HANDLE_VALUE){last_open_error=GetLastError();if(verbose)status("HID read open failed "+std::to_string(last_open_error));continue;}
    HIDD_ATTRIBUTES a{};a.Size=sizeof(a);if(HidD_GetAttributes(d->h,&a)&&verbose)status("HID attributes VID="+numhex(a.VendorID)+" PID="+numhex(a.ProductID)+" version="+numhex(a.VersionNumber));
    if(!HidD_GetPreparsedData(d->h,&d->prep)||HidP_GetCaps(d->prep,&d->caps)!=HIDP_STATUS_SUCCESS){if(verbose)status("HID could not get preparsed report caps");continue;}
    auto&c=d->caps;if(verbose)status("HID caps page="+numhex(c.UsagePage)+" usage="+numhex(c.Usage)+" input="+std::to_string(c.InputReportByteLength)+" output="+std::to_string(c.OutputReportByteLength)+" feature="+std::to_string(c.FeatureReportByteLength)+" valueCaps="+std::to_string(c.NumberInputValueCaps)+" buttonCaps="+std::to_string(c.NumberInputButtonCaps));
    USHORT n=c.NumberInputValueCaps;d->values.resize(n);if(n&&HidP_GetValueCaps(HidP_Input,d->values.data(),&n,d->prep)==HIDP_STATUS_SUCCESS){d->values.resize(n);if(verbose)for(auto&v:d->values)status("HID input value id="+std::to_string(v.ReportID)+" page="+numhex(v.UsagePage)+" usage="+numhex(v.IsRange?v.Range.UsageMin:v.NotRange.Usage)+" logical="+std::to_string(v.LogicalMin)+".."+std::to_string(v.LogicalMax)+" bits="+std::to_string(v.BitSize));}else d->values.clear();
    n=c.NumberInputButtonCaps;d->buttons.resize(n);if(n&&HidP_GetButtonCaps(HidP_Input,d->buttons.data(),&n,d->prep)==HIDP_STATUS_SUCCESS){d->buttons.resize(n);if(verbose)for(auto&v:d->buttons)status("HID input button id="+std::to_string(v.ReportID)+" page="+numhex(v.UsagePage)+" usage="+numhex(v.IsRange?v.Range.UsageMin:v.NotRange.Usage));}else d->buttons.clear();
    std::array<bool,256> advertised_features{};
    n=c.NumberFeatureValueCaps;std::vector<HIDP_VALUE_CAPS> features(n);if(n&&HidP_GetValueCaps(HidP_Feature,features.data(),&n,d->prep)==HIDP_STATUS_SUCCESS){
      features.resize(n);
      for(auto&v:features){
        advertised_features[v.ReportID]=true;
        if(verbose)status("HID feature descriptor type=0x03 id="+numhex(v.ReportID)+" usage page="+numhex(v.UsagePage)+" usage="+numhex(v.IsRange?v.Range.UsageMin:v.NotRange.Usage)+" logical="+std::to_string(v.LogicalMin)+".."+std::to_string(v.LogicalMax)+" physical="+std::to_string(v.PhysicalMin)+".."+std::to_string(v.PhysicalMax)+" bitSize="+std::to_string(v.BitSize)+" count="+std::to_string(v.ReportCount));
        if(v.ReportID==5)d->feature5=true;
      }
    }
    // USB capture has to be initialized before any optional diagnostic report,
    // especially report 8, which can fail on the USB firmware.
    if(usb&&request_capture&&d->feature5&&c.UsagePage>=0xff00&&c.FeatureReportByteLength>=4&&c.FeatureReportByteLength<=4096){
      std::vector<uint8_t> prior(c.FeatureReportByteLength,0);prior[0]=5;
      BOOL got=HidD_GetFeature(d->h,prior.data(),ULONG(prior.size()));DWORD err=got?0:GetLastError();
      if(!got)status("USB capture mode read failed "+std::to_string(err));
      else if(!syncproto::windows_usb_mode_readback(prior)){status("USB capture: unexpected mode report "+hex(prior.data(),prior.size())+"; not changing mode");}
      else{
        if(verbose)status("USB current mode report "+hex(prior.data(),prior.size()));
        if(prior[3]==4){if(verbose)status("USB capture mode already active");}
        else {
          auto report=syncproto::windows_usb_mode(4,c.FeatureReportByteLength);
          if(verbose)status("USB live capture feature report "+hex(report.data(),report.size()));
          BOOL ok=HidD_SetFeature(d->h,report.data(),ULONG(report.size()));DWORD set_err=ok?0:GetLastError();
          if(!ok)status("USB live capture request failed "+std::to_string(set_err));
          else {
            std::vector<uint8_t> actual(c.FeatureReportByteLength,0);actual[0]=5;
            BOOL verified=HidD_GetFeature(d->h,actual.data(),ULONG(actual.size()));DWORD read_err=verified?0:GetLastError();
            if(!verified)status("USB capture mode readback failed "+std::to_string(read_err));
            else if(!syncproto::windows_usb_mode_readback(actual)||actual[3]!=4)status("USB capture mode not confirmed: "+hex(actual.data(),actual.size()));
            else if(verbose)status("USB capture mode confirmed: "+hex(actual.data(),actual.size()));
          }
        }
      }
    }
    // Diagnostic only: inspect feature button descriptors too, then GET one
    // of each distinct report ID advertised by this collection. Never write
    // any unknown report or guess a battery value. Input reports continue to
    // appear in the existing verbose live stream.
    if(verbose&&c.FeatureReportByteLength>0&&c.FeatureReportByteLength<=4096){
      n=c.NumberFeatureButtonCaps;std::vector<HIDP_BUTTON_CAPS> feature_buttons(n);
      if(n&&HidP_GetButtonCaps(HidP_Feature,feature_buttons.data(),&n,d->prep)==HIDP_STATUS_SUCCESS){
        feature_buttons.resize(n);
        for(auto&v:feature_buttons){advertised_features[v.ReportID]=true;status("HID feature button type=0x03 id="+numhex(v.ReportID)+" usage page="+numhex(v.UsagePage)+" usage="+numhex(v.IsRange?v.Range.UsageMin:v.NotRange.Usage));}
      }
      status("HID GET_REPORT feature diagnostics (read-only; descriptor buffer length="+std::to_string(c.FeatureReportByteLength)+")");
      for(int rid=0;rid<256&&!stop_;++rid){
        if(!advertised_features[rid])continue;
        if(usb&&rid==8){status("USB GET_REPORT id=0x8 skipped (unsupported by tested firmware)");continue;}
        std::vector<uint8_t> report(c.FeatureReportByteLength,0);report[0]=uint8_t(rid);
        const std::string prefix="HID GET_REPORT type=0x03 (Feature) id="+numhex(rid)+" buffer_len="+std::to_string(report.size());
        status(prefix+" requesting");
        BOOL got=HidD_GetFeature(d->h,report.data(),ULONG(report.size()));DWORD err=got?0:GetLastError();
        if(got)status(prefix+" bytes="+hex(report.data(),report.size()));
        else status(prefix+" failed Windows error "+std::to_string(err));
      }
      status("HID feature diagnostics complete");
    }
    if(!usb&&request_capture&&d->feature5&&c.UsagePage>=0xff00&&c.FeatureReportByteLength>=4){
      // Original Windows VDC uses four-byte mode reports, not the USB Linux command.
      uint8_t prior[4]{5,0,0,0};BOOL got=HidD_GetFeature(d->h,prior,4);
      if(verbose)status(got?"HID current mode report "+hex(prior,4):"HID get mode failed "+std::to_string(GetLastError()));
      auto report=syncproto::windows_mode(4);if(verbose)status("HID live capture feature report "+hex(report.data(),report.size()));
      BOOL ok=HidD_SetFeature(d->h,report.data(),ULONG(report.size()));DWORD err=ok?0:GetLastError();
      if(!ok)status("HID live capture request failed "+std::to_string(err));else if(verbose)status("HID live capture feature accepted");
      if(ok){uint8_t actual[4]{5,0,0,0};BOOL verified=HidD_GetFeature(d->h,actual,4);if(!verified)status("HID readback failed "+std::to_string(GetLastError()));else if(actual[3]!=4)status("HID capture mode readback is not 4: "+std::to_string(actual[3]));else if(verbose)status("HID resulting mode report "+hex(actual,4));}
    }
    d->kind=c.UsagePage==0x0d?"pen":"vendor";if(c.InputReportByteLength<2||c.InputReportByteLength>4096){if(verbose)status("HID collection has no usable input report");continue;}d->bytes.resize(c.InputReportByteLength);d->event=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!d->event)continue;d->ov.hEvent=d->event;devices.push_back(std::move(d));if(devices.size()>=8)break;
  }
  SetupDiDestroyDeviceInfoList(info);if(verbose)status("HID enumeration complete, matching="+std::to_string(matching)+" readable="+std::to_string(devices.size()));if(devices.empty()){status("HID disconnected: no readable Sync collection (matching="+std::to_string(matching)+", last open error="+std::to_string(last_open_error)+")");return;}connected=true;state.connected(usb);status(std::string("HID ")+(usb?"USB":"Bluetooth")+" connected");
  Device*selected=nullptr;bool last_down=false;
  while(!stop_){std::vector<HANDLE> events;std::vector<Device*> map;
   for(auto&d:devices){if(!d->live)continue;if(!d->pending){ResetEvent(d->event);d->ov.Internal=0;d->ov.InternalHigh=0;DWORD n=0;BOOL ok=ReadFile(d->h,d->bytes.data(),DWORD(d->bytes.size()),&n,&d->ov);if(!ok&&GetLastError()!=ERROR_IO_PENDING){status("HID "+d->kind+" ReadFile failed "+std::to_string(GetLastError()));d->live=false;if(selected==d.get()){if(last_down)receive({0,0,0,clock_ms(),false,origin},0);selected=nullptr;last_down=false;}continue;}d->pending=true;}
    events.push_back(d->event);map.push_back(d.get());
   }
   if(events.empty())break;DWORD w=WaitForMultipleObjects(DWORD(events.size()),events.data(),FALSE,150);if(w==WAIT_TIMEOUT)continue;if(w<WAIT_OBJECT_0||w>=WAIT_OBJECT_0+events.size()){status("HID wait failed "+std::to_string(GetLastError()));break;}auto*d=map[w-WAIT_OBJECT_0];DWORD n=0;
   BOOL ok=GetOverlappedResult(d->h,&d->ov,&n,FALSE);if(!ok&&GetLastError()==ERROR_IO_INCOMPLETE)continue;d->pending=false;if(!ok){status("HID "+d->kind+" overlapped read error "+std::to_string(GetLastError()));d->live=false;if(selected==d){if(last_down)receive({0,0,0,clock_ms(),false,origin},0);selected=nullptr;last_down=false;}continue;}
   d->count=n;++d->received;if(verbose)status("HID "+d->kind+" #"+std::to_string(d->received)+" len="+std::to_string(n)+" bytes="+hex(d->bytes.data(),n));
   ink::Sample s{};uint8_t flags=0;if(decode(*d,origin,pressure_max,s,flags)){
     if(!selected&&(s.down||(flags&0x70)||(d->kind=="vendor"&&d->bytes[0]==3&&(flags&0x04)))){selected=d;status("HID selected "+d->kind+" collection for ink");}
     if(selected==d){if(verbose)status("HID normalized x="+std::to_string(s.x)+" y="+std::to_string(s.y)+" p="+std::to_string(s.pressure)+" down="+std::to_string(s.down)+" flags="+numhex(flags));last_down=s.down;receive(s,flags);}
   }else if(verbose)status("HID packet did not match capture or pen usages");
  }
  if(last_down)receive({0,0,0,clock_ms(),false,origin},0);if(verbose)for(auto&d:devices)status("HID "+d->kind+" total reports="+std::to_string(d->received));status("HID disconnected");
  }); // a fresh connection session, with fresh handles and decoder
 });
}

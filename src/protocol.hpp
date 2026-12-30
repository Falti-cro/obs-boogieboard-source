#pragma once
#include "ink.hpp"
#include <cstdint>
#include <array>
#include <functional>
#include <vector>
namespace syncproto {
// Wire format derived from Kent Displays' MIT-licensed Android SDK:
// https://github.com/kent-displays/boogie-board-sync-sdk-android
inline uint16_t crc(const uint8_t*p,size_t n){uint16_t val=0xffff;for(size_t i=0;i<n;++i){val^=p[i];for(int j=0;j<8;++j)val=(val&1)?uint16_t((val>>1)^0x8408):uint16_t(val>>1);}return val;}
inline std::vector<uint8_t> frame(const std::vector<uint8_t>&p){std::vector<uint8_t> out{0xc0};for(auto b:p){if(b==0xc0){out.push_back(0xdb);out.push_back(0xdc);}else if(b==0xdb){out.push_back(0xdb);out.push_back(0xdd);}else out.push_back(b);}auto c=crc(p.data(),p.size());out.push_back(uint8_t(c));out.push_back(uint8_t(c>>8));out.push_back(0xc0);return out;}
inline std::vector<uint8_t> mode(uint8_t m){return frame({0,0x53,0x05,0x05,0,m});}
inline bool pen_button_pressed(uint8_t flags){return (flags&0x02)!=0;}
 // Barrel reports arrive repeatedly while held. Toggle once on a rising edge.
 // An out-of-range report is not evidence that the physical button was released.
 struct PenColorToggle {
   bool secondary=false,button_down=false;
   bool update(uint8_t flags){
     if(!(flags&0x04))return false;
     bool pressed=pen_button_pressed(flags),changed=pressed&&!button_down;
     if(changed)secondary=!secondary;
     button_down=pressed;return changed;
   }
   void reconnect(){button_down=false;}
   void primary(){secondary=false;}
 };

// SAVE press arrives before the board finishes its own PDF. Save our PNG
// once per press, and handle a completion-only report as a fallback.
struct SaveButton {
 bool pressed=false,completed=false,handled=false;
 bool update(uint8_t flags){
  const bool p=(flags&0x40)!=0,c=(flags&0x10)!=0;
  bool save=p&&!pressed;
  if(save)handled=true;
  if(c&&!completed){if(!handled)save=true;handled=false;}
  pressed=p;completed=c;return save;
 }
 void reconnect(){pressed=completed=handled=false;}
};
inline bool erase_completed_edge(uint8_t previous,uint8_t flags){return (flags&0x20)&&!(previous&0x20);}
struct Report {uint16_t x=0,y=0,pressure=0;uint8_t flags=0;};
inline uint16_t le(const uint8_t*p){return uint16_t(p[0]|(uint16_t(p[1])<<8));}
inline Report payload(const uint8_t*p){return {le(p),le(p+2),le(p+4),p[6]};}
inline ink::Sample normalize(Report r,ink::Origin src,double t,double maxPressure=255,double maxX=20280,double maxY=13942){return {ink::clamp(r.x/maxX,0,1),ink::clamp(r.y/maxY,0,1),ink::clamp(r.pressure/maxPressure,0,1),t,(r.flags&1)!=0,src};}
class Decoder{
 std::vector<uint8_t> buf;bool active=false,esc=false,invalid=false;
public:
 uint64_t valid=0,bad=0;
 void feed(const uint8_t*p,size_t n,const std::function<void(Report)>&accept){
  for(size_t i=0;i<n;++i){uint8_t b=p[i];if(b==0xc0){if(active&&!buf.empty()){
   if(!invalid&&!esc&&buf.size()==12&&buf[0]==1&&(buf[1]>>4)==0xa&&crc(buf.data(),buf.size())==0){++valid;accept(payload(buf.data()+3));}else if(!invalid&&buf.size()>=4&&crc(buf.data(),buf.size())==0){}else ++bad;
   }buf.clear();active=true;esc=false;invalid=false;continue;}
   if(!active||invalid)continue;
   if(esc){esc=false;if(b==0xdc)b=0xc0;else if(b==0xdd)b=0xdb;else{invalid=true;continue;}}
   else if(b==0xdb){esc=true;continue;}
   if(buf.size()>=256){invalid=true;continue;}buf.push_back(b);
  }
 }
};
// Windows VDC live vendor HID report 3, 10-bit pressure and seven-byte payload.
// Some Linux USB firmwares use report 1; retain that USB-only fallback.
inline std::array<uint8_t,4> windows_mode(uint8_t m){return {5,5,0,m};}
// Windows USB HIDClass requires FeatureReportByteLength (7 on the Sync),
// including the report ID and trailing zero padding. Keep Bluetooth's
// existing four-byte feature path unchanged.
inline std::vector<uint8_t> windows_usb_mode(uint8_t m,size_t len){
 if(len<4||len>4096)return {};std::vector<uint8_t> report(len,0);auto mode=windows_mode(m);std::copy(mode.begin(),mode.end(),report.begin());return report;
}
inline bool windows_usb_mode_readback(const std::vector<uint8_t>&r){return r.size()>=4&&r[0]==5&&r[1]==5&&r[2]==0&&(r[3]==1||r[3]==3||r[3]==4||r[3]==5);}
inline bool windows_hid_report(const uint8_t*p,size_t n,bool usb,Report&out){
 if(n!=8||(p[0]!=3&&!(usb&&p[0]==1)))return false;
 out=payload(p+1);if(p[0]==3)out.pressure&=0x03ff;return true;
}
inline bool usb_report(const uint8_t*p,size_t n,Report&out){if(n!=8||p[0]!=1)return false;out=payload(p+1);return true;}
}

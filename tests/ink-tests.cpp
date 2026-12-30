#include "ink.hpp"
#include "protocol.hpp"
#include "obex-probe.hpp"
#include "connection.hpp"
#include <thread>
#include <iostream>
#include <cstdlib>
void check(bool v,const char* s){if(!v){std::cerr<<s<<"\n";std::exit(1);}}
int main(){
 ink::Document d;ink::Sample m{.1,.2,.7,1,true,ink::Origin::Mouse};
 check(d.push(m,0xff123456),"mouse begin");check(!d.push({.2,.3,.4,2,true,ink::Origin::Bluetooth},0),"avoid mixing inputs");
 m.x=.2;m.time_ms=10;check(d.push(m,0),"mouse move");check(d.end(ink::Origin::Mouse),"mouse end");
 syncproto::Report raw{2028,2788,178,5};auto bt=syncproto::normalize(raw,ink::Origin::Bluetooth,11);
 check(d.push(bt,0xff123456),"BT same engine");check(std::abs(d.strokes[1].points[0].x-d.strokes[0].points[0].x)<.001,"normalized x match");
 check(std::abs(bt.pressure-178./255)<.001,"pressure normalization");
 d.end(ink::Origin::Bluetooth);
 ink::Brush b;auto o=ink::outline(d.strokes[0].points,b);check(o.left.size()>3&&o.right.size()==o.left.size(),"nib outline");check(o.caps.size()==2,"tip caps");double thickness=ink::norm(o.left[o.left.size()/2]-o.right[o.right.size()/2]);check(thickness>0,"positive thickness");
 b.aspect=.15;b.nib=0;auto horiz=ink::outline({{100,100,.9,1},{500,100,.9,100}},b);auto vert=ink::outline({{100,100,.9,1},{100,500,.9,100}},b);check(ink::norm(vert.left[100]-vert.right[100])>3*ink::norm(horiz.left[100]-horiz.right[100]),"calligraphy direction");
 uint8_t u[]={1,0xec,7,0xe4,10,178,0,5};syncproto::Report h{};check(syncproto::usb_report(u,8,h),"usb adapter report");check(h.x==2028&&h.y==2788,"usb coordinates");
 uint8_t w[]={3,0xec,7,0xe4,10,0x55,0xfc,5};check(syncproto::windows_hid_report(w,8,false,h)&&h.x==2028&&h.y==2788&&h.pressure==85&&h.flags==5,"Windows vendor capture report 3 with 10-bit pressure");check(!syncproto::windows_hid_report(u,8,false,h),"Bluetooth rejects report 1");check(syncproto::windows_hid_report(u,8,true,h),"USB retains report 1");check(syncproto::windows_mode(4)==std::array<uint8_t,4>{5,5,0,4},"Windows live capture feature bytes");
 check(syncproto::windows_usb_mode(4,7)==std::vector<uint8_t>{5,5,0,4,0,0,0},"USB padded capture mode exact physical test bytes");
 check(syncproto::windows_usb_mode(4,3).empty()&&syncproto::windows_usb_mode(4,4097).empty(),"USB feature length guard");
 check(syncproto::windows_usb_mode_readback({5,5,0,1,0,0,0})&&syncproto::windows_usb_mode_readback({5,5,0,4,0,0,0})&&syncproto::windows_usb_mode_readback({5,5,0,5,0,0,0}),"USB mode confirmation");
 check(!syncproto::windows_usb_mode_readback({5,0,0,4,0,0,0})&&!syncproto::windows_usb_mode_readback({5,5,0}),"Reject malformed USB mode readback");
 check(!syncproto::erase_completed_edge(0,0x80)&&syncproto::erase_completed_edge(0x80,0xa0)&&!syncproto::erase_completed_edge(0xa0,0xa0)&&syncproto::erase_completed_edge(0,0x20),"physical erase saves once on completed edge, even if press missing");
 check(syncproto::pen_button_pressed(0x7)&&syncproto::pen_button_pressed(0x6)&&!syncproto::pen_button_pressed(5),"barrel switch independent of tip");
 syncproto::SaveButton button;
 check(!button.update(0)&&button.update(0x40)&&!button.update(0x40),"SAVE press once");
 check(!button.update(0x50)&&!button.update(0x10)&&!button.update(0),"SAVE completion does not duplicate");
 check(button.update(0x40)&&!button.update(0)&&!button.update(0x10)&&!button.update(0),"released before completion still one save");
 check(button.update(0x10)&&!button.update(0x10)&&!button.update(0),"completion only fallback");
 check(button.update(0x50)&&!button.update(0x50)&&!button.update(0),"combined press and completion");
 button.reconnect();check(button.update(0x40),"new session accepts SAVE");
 syncproto::PenColorToggle toggle;
 check(!toggle.update(4)&&!toggle.secondary,"starts on color 1");
 check(toggle.update(6)&&toggle.secondary,"hover press toggles to color 2");
 check(!toggle.update(6)&&!toggle.update(7)&&toggle.secondary,"holding or touching does not repeat toggle");
 check(!toggle.update(0)&&!toggle.update(6)&&toggle.secondary,"proximity loss alone does not count as release");
 check(!toggle.update(5)&&toggle.secondary,"release retains color 2");
 check(toggle.update(7)&&!toggle.secondary,"second press switches to color 1");
 check(!toggle.update(4)&&!toggle.secondary,"release retains color 1");
 check(toggle.update(6)&&toggle.secondary,"third press switches to color 2");
 toggle.reconnect();check(toggle.secondary,"reconnect preserves selection");toggle.primary();check(!toggle.secondary,"color hotkey returns to primary");

 // Start threshold: no marks from accidental light contact; don't trim
 // an accepted stroke's delicate ending or interfere with hover and buttons.
 ink::Document threshold;
 const double minimum=.035;
 auto push_pen=[&](ink::Sample sample){return threshold.push(ink::filter_pen_start(sample,threshold,minimum),0xff000000,true);};
 ink::Sample low{.1,.2,.01,100,true,ink::Origin::Bluetooth};
 check(!push_pen(low)&&threshold.strokes.empty(),"light contact rejected");
 low.x=.15;low.time_ms=110;
 check(!push_pen(low)&&threshold.strokes.empty(),"light scribble rejected");
 low.pressure=.04;low.x=.2;low.time_ms=120;
 check(push_pen(low)&&threshold.strokes.size()==1&&threshold.strokes[0].points.size()==1,"begin at first qualifying point without backfilling");
 low.pressure=.001;low.x=.25;low.time_ms=130;
 check(push_pen(low)&&threshold.strokes[0].points.size()==2&&threshold.strokes[0].points.back().p==.001,"light stroke ending preserved");
 low.down=false;low.time_ms=140;
 check(push_pen(low)&&!threshold.active,"physical lift ends stroke");
 low.down=true;low.x=.3;low.time_ms=150;
 check(!push_pen(low)&&threshold.strokes.size()==1,"next stroke requires threshold again");
 low.origin=ink::Origin::Usb;low.pressure=.03;
 check(!push_pen(low),"USB same threshold");
 low.pressure=.035;
 check(push_pen(low),"exact boundary accepted");
 threshold.clear();low.pressure=0;
 check(threshold.push(ink::filter_pen_start(low,threshold,0),0xff000000),"zero disables filtering");
 threshold.clear();low.origin=ink::Origin::Mouse;
 check(push_pen(low),"mouse simulation unaffected");
 ink::Document colors;ink::Sample pen{.2,.3,.6,100,true,ink::Origin::Bluetooth};check(colors.push(pen,0xff123456,true),"color1 begin");pen.x=.25;pen.time_ms=110;check(colors.push(pen,0xffabcdef,true),"barrel switch changes color midstroke");check(colors.strokes.size()==2&&colors.strokes[0].color==0xff123456&&colors.strokes[1].color==0xffabcdef,"preserve previous color");check(colors.strokes[1].points.front().x==colors.strokes[0].points.back().x,"continuous color junction");pen.x=.3;pen.time_ms=120;check(colors.push(pen,0xff123456,true)&&colors.strokes.size()==3&&colors.strokes.back().color==0xff123456,"release returns to primary color");
 auto f=syncproto::frame({1,0xa1,1,0xec,7,0xe4,10,178,0,5});syncproto::Decoder dec;int calls=0;for(auto v:f)dec.feed(&v,1,[&](auto r){++calls;check(r.x==2028&&r.y==2788&&r.pressure==178,"framed report");});check(calls==1,"fragmented frame");
 auto bad=f;bad[4]^=1;dec.feed(bad.data(),bad.size(),[&](auto){++calls;});check(calls==1,"CRC rejects bad report");
 auto cap=syncproto::mode(4);check(cap.front()==0xc0&&cap.back()==0xc0,"capture framing");check(syncproto::crc(cap.data()+1,cap.size()-2)==0,"capture CRC");
 // Tiny i-dot loops preserve their geometry at the default high smoothing.
 for(double radius : {2.,4.,8.}){
   std::vector<ink::Point> loop;
   for(int i=0;i<=36;++i){double angle=2*ink::pi*i/36.;loop.push_back({100+radius*std::cos(angle),100+radius*std::sin(angle),.55,double(i)*3.,0});}
   auto q=ink::refine(loop,ink::Brush{});double ymin=1e9,ymax=-1e9;
   for(auto p:q){ymin=std::min(ymin,p.y);ymax=std::max(ymax,p.y);}
   check(ymax-ymin>=1.55*radius,"small circle retains at least 77% diameter");
   auto outline=ink::outline(loop,ink::Brush{});check(!outline.caps.empty(),"small loop has NIB footprint");
   if(radius<=4.)check(outline.left.empty()&&outline.caps.size()>4,"tiny circle uses swept ellipse stamps");
   check(ink::dist(q.front(),q.back())<.01,"closed loop stays closed");
 }
 auto dot=ink::outline({{100,100,.5,1}},ink::Brush{});check(dot.caps.size()==1&&dot.caps.front().rx>0,"single dot visible");
 auto detail=ink::detail_for({{0,0,.4,0},{80,0,.4,80}});check(detail.factor==1&&detail.spacing==ink::step&&!detail.stamp,"normal strokes retain original spatial scale");
 d.clear();check(d.strokes.empty()&&!d.active&&d.count==0,"clear");
 ConnectionLog logs;
 check(logs.transition(ConnectionState::Connecting).empty(),"start does not spam retry messages");
 check(logs.transition(ConnectionState::Disconnected)=="Boogieboard not available. Retrying automatically...","first unavailable is readable");
 check(logs.transition(ConnectionState::Connecting).empty()&&logs.transition(ConnectionState::Disconnected).empty(),"failed retries quiet");
 check(logs.transition(ConnectionState::Bluetooth)=="Bluetooth connected","initial connect");
 check(logs.ready()&&!logs.ready(),"ready only once per connection");
 check(logs.transition(ConnectionState::Disconnected)=="Bluetooth connection lost. Reconnecting automatically...","connection lost once");
 check(!logs.ready()&&logs.transition(ConnectionState::Connecting).empty()&&logs.transition(ConnectionState::Disconnected).empty(),"loss retry quiet");
 check(logs.transition(ConnectionState::Bluetooth)=="Bluetooth reconnected"&&logs.ready(),"automatic reconnect and ready");
 check(logs.transition(ConnectionState::Disconnected,true).empty()&&!logs.ready(),"manual stop not called a loss");
 logs.reset();
 check(logs.transition(ConnectionState::Usb)=="USB connected","USB uses human readable transport");
 check(logs.transition(ConnectionState::Disconnected)=="USB connection lost. Reconnecting automatically...","USB loss");
 // OBEX diagnostics only emit CONNECT, capability GET and DISCONNECT.
 auto obc=obexdiag::connect_packet();
 check(obc.size()==26&&obc[0]==0x80&&obc[2]==26&&obc[7]==0x46,"FTP target connect packet");
 auto obd=obexdiag::connect_packet(false);
 check(obd==obexdiag::Bytes{0x80,0,7,0x10,0,0x0f,0xff},"default OBEX connect no target");
 auto obempty=obexdiag::capability_get(0x12345678,false,true);
 check(obempty[8]==0x01&&obempty[9]==0&&obempty[10]==3&&obempty[11]==0x42,"empty Name fallback, precise capability type");
 check(obexdiag::capability_get(std::nullopt)[3]==0x42,"default capability GET has no connection ID");
 auto obg=obexdiag::capability_get(0x12345678);
 check(obg[0]==0x83&&obg[3]==0xcb&&obexdiag::be32(obg.data()+4)==0x12345678&&obg[8]==0x42,"capability GET type header and ID");
 check(obg.back()==0&&obexdiag::be16(obg.data()+1)==obg.size(),"capability type NUL and packet length");
 check(obexdiag::capability_get(0x12345678,true).size()==8&&obexdiag::disconnect_packet(0x12345678)[0]==0x81,"continue and disconnect packets");
 obexdiag::Response obr;
 check(obexdiag::parse({0xa0,0,12,0x10,0,0x0f,0xff,0xcb,0x12,0x34,0x56,0x78},true,obr)&&obr.connection==0x12345678,"CONNECT response parser");
 check(obexdiag::parse({0x90,0,9,0x48,0,6,'a','b','c'},false,obr)&&obr.body==obexdiag::Bytes{'a','b','c'},"CONTINUE body parser");
 check(obexdiag::parse({0xa0,0,8,0x49,0,5,'d','e'},false,obr)&&obr.body==obexdiag::Bytes{'d','e'},"END BODY parser");
 check(!obexdiag::parse({0xa0,0,8,0x49,0,9,'d','e'},false,obr),"malformed lengths rejected");
 check(obexdiag::parse({0xc4,0,3},false,obr)&&obr.code==0xc4,"not-found response handled");
 // Retry failed, then successful, then failed sessions. Never retry a manual stop.
 std::atomic<bool> stop{false};RetryWait retry;int attempts=0;std::vector<bool> quiet;
 reconnect_until_stopped(stop,retry,[&](bool q,bool&connected){
  quiet.push_back(q);++attempts;connected=attempts==2;
  if(attempts==4)retry.cancel(stop);
 },std::chrono::milliseconds(1));
 check(attempts==4&&quiet==std::vector<bool>{false,true,false,true},"retry after failure, reset quiet after connection, cancel stops");
 int after_stop=0;reconnect_until_stopped(stop,retry,[&](bool,bool&){++after_stop;},std::chrono::milliseconds(1));
 check(after_stop==0,"manual disconnect suppresses retries");
 stop=false;std::atomic<bool> ready{false};bool timeout=true;
 auto start=std::chrono::steady_clock::now();
 std::thread waiter([&]{ready=true;timeout=retry.wait(stop);});
 while(!ready)std::this_thread::yield();
 std::this_thread::sleep_for(std::chrono::milliseconds(20));retry.cancel(stop);waiter.join();
 check(!timeout&&std::chrono::steady_clock::now()-start<std::chrono::seconds(2),"cancel wakes reconnect wait without three-second delay");
 std::cout<<"common input, decoder, CRC, calligraphy and reconnect tests passed\n";
}

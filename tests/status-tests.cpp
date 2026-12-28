#include "status-overlay.hpp"
#include <cstdlib>
#include <iostream>
#include <vector>
void check(bool ok,const char*message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
int main(){
 std::vector<ConnectionState> states;
 auto callback=[&](ConnectionState s){states.push_back(s);};
 {ConnectionRun run(callback);}
 check(states==std::vector<ConnectionState>{ConnectionState::Connecting,ConnectionState::Disconnected},"early failure transitions");
 states.clear();{ConnectionRun run(callback);run.connected(false);}
 check(states==std::vector<ConnectionState>{ConnectionState::Connecting,ConnectionState::Bluetooth,ConnectionState::Disconnected},"Bluetooth transitions");
 states.clear();{ConnectionRun run(callback);run.connected(true);}
 check(states==std::vector<ConnectionState>{ConnectionState::Connecting,ConnectionState::Usb,ConnectionState::Disconnected},"USB transitions");
 QImage original(2000,1376,QImage::Format_RGBA8888_Premultiplied);original.fill(Qt::transparent);
 const ConnectionState options[]={ConnectionState::Disconnected,ConnectionState::Connecting,ConnectionState::Bluetooth,ConnectionState::Usb};
 const QColor expected[]={QColor(128,128,128),QColor(255,194,71),QColor(38,133,255),QColor(239,59,59)};
 for(int i=0;i<4;i++){const auto badge=status_sprite(options[i],false,QColor(11,29,53));
  check(badge.size()==QSize(status_width,status_height),"small overlay");
  check(badge.pixelColor(75,26)==QColor(11,29,53),"exact current ink");
  check(badge.pixelColor(0,0).alpha()==0,"transparent outside icon");
  bool found=false;for(int y=0;y<52;y++)for(int x=0;x<48;x++)if(badge.pixelColor(x,y)==expected[i])found=true;
  check(found,"connection symbol color");
  check(original.pixelColor(34,1342).alpha()==0,"ink remains unchanged");
 }
 auto black=status_sprite(ConnectionState::Bluetooth,false,Qt::black);
 auto red=status_sprite(ConnectionState::Bluetooth,false,Qt::red);
 check(black.pixelColor(75,26)==QColor(Qt::black)&&red.pixelColor(75,26)==QColor(Qt::red),"swatch changes on pen toggle");
 check(status_sprite(ConnectionState::Disconnected,false,Qt::black)!=status_sprite(ConnectionState::Disconnected,true,Qt::black),"USB vs Bluetooth disconnected icons");
 SaveFlash save;check(!save.visible(1000),"no icon until save succeeds");
 save.record(false,1000);check(!save.visible(1000),"failed save stays hidden");
 save.record(true,1000);check(save.visible(1000)&&save.visible(1999)&&!save.visible(2000),"success icon lasts one second");
 save.record(true,3000);save.record(true,3500);check(save.visible(4499)&&!save.visible(4500),"new save extends display");
 auto disk=save_sprite();check(disk.size()==QSize(save_icon_size,save_icon_size)&&disk.pixelColor(0,0).alpha()==0&&disk.pixelColor(24,37).green()>150,"transparent floppy disk sprite");
 // Manual portrait uses the inverse of the OBS clockwise scene transform.
 auto badge=status_sprite(ConnectionState::Bluetooth,false,Qt::red);
 auto turn=orient_overlay(badge,true);
 check(turn.size()==QSize(status_height,status_width),"portrait dimensions swapped");
 check(turn.pixelColor(26,24)==QColor(Qt::red),"swatch is above Bluetooth in source");
 check(turn.transformed(QTransform().rotate(90),Qt::FastTransformation)==badge,"OBS rotation restores both symbols exactly");
 auto disk_turn=orient_overlay(disk,true);
 check(disk_turn.transformed(QTransform().rotate(90),Qt::FastTransformation)==disk,"diskette upright after OBS rotation");
 const auto a=status_region(false,2000,1376),v=status_region(true,2000,1376);
 const auto s=save_region(false,true,2000,1376),zs=save_region(true,true,2000,1376);
 check(a.x==10&&a.y==1316&&a.w==100&&a.h==52,"landscape unchanged");
 check(v.x==1940&&v.y==1266&&v.w==52&&v.h==100,"portrait stack at lower right");
 check(zs.x==1942&&zs.y==1212&&zs.y+zs.h<v.y,"diskette above swatch");
 check(1376-v.y-v.h==10&&v.x==2000-60,"status restored to lower left");
 check(1376-zs.y-zs.h==s.x&&zs.x==2000-58,"save restored after status");
 check(save_region(true,false,2000,1376).y==1318,"lone portrait save stays in lower corner");
 auto cursor=pen_sprite();check(cursor.size()==QSize(pen_size,pen_size),"pen sprite size");
 check(cursor.pixelColor(pen_tip_x,pen_tip_y).alpha()>0,"pen tip anchor");
 check(cursor.pixelColor(0,0).alpha()==0,"transparent outside pen");
 PenPointer pointer;check(!pointer.visible(0),"initially hidden");
 pointer.update(.25,.75,false,4,50);check(pointer.visible(50)&&pointer.x==.25&&pointer.y==.75,"hover");
 pointer.update(.4,.6,true,5,80);check(pointer.visible(80)&&pointer.x==.4,"pen down");
 check(!pointer.visible(581),"stale pointer expires");
 pointer.update(.1,.2,false,0,90);check(!pointer.visible(90),"out of range");
 pointer.update(.1,.2,true,1,100);check(pointer.visible(100),"plain HID pen down");
 pointer.update(.1,.2,false,0x40,101);check(!pointer.visible(101),"board save doesn't move cursor");
 pointer.update(.4,.5,false,4,102);pointer.reset();check(!pointer.visible(102),"disconnect hides cursor");
 for(double x:{0.,.5,1.})for(double y:{0.,.5,1.}){
  auto r=pen_region(x,y,2000,1376);
  check(r.w>0&&r.h>0&&r.x>=0&&r.y>=0&&r.x+r.w<=2000&&r.y+r.h<=1376,"cursor clips to canvas");
  check(r.sx>=0&&r.sy>=0&&r.sx+r.w<=pen_size&&r.sy+r.h<=pen_size,"valid sprite crop");
  check(r.x+pen_tip_x-r.sx==int(std::lround(x*1999))&&r.y+pen_tip_y-r.sy==int(std::lround(y*1375)),"nib anchor preserved");
 }
 std::cout<<"connection, swatch and pen pointer tests passed\n";
}

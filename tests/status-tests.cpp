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
 QImage ink(2000,1376,QImage::Format_RGBA8888_Premultiplied);ink.fill(Qt::transparent);
 const ConnectionState options[]={ConnectionState::Disconnected,ConnectionState::Connecting,ConnectionState::Bluetooth,ConnectionState::Usb};
 const QColor expected[]={QColor(128,128,128),QColor(255,194,71),QColor(38,133,255),QColor(239,59,59)};
 for(int i=0;i<4;i++){QImage preview=ink;paint_connection_indicator(preview,options[i]);
  check(preview.pixelColor(34,1342)==expected[i],"status colors");
  check(ink.pixelColor(34,1342).alpha()==0,"saved ink never mutated");
  check(preview.pixelColor(100,1342).alpha()==0&&preview.pixelColor(34,1280).alpha()==0,"confined to corner");
  // A 90 degree rotation of the round badge must look essentially identical.
  auto icon=preview.copy(12,1320,44,44);int total=0;
  for(int y=0;y<44;y++)for(int x=0;x<44;x++){QColor a=icon.pixelColor(x,y),b=icon.pixelColor(43-y,x);total+=std::abs(a.alpha()-b.alpha())+std::abs(a.red()-b.red())+std::abs(a.green()-b.green())+std::abs(a.blue()-b.blue());}
  check(total<44*44*12,"rotational symmetry");
 }
 std::cout<<"connection state and overlay tests passed\n";
}

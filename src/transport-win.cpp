#include <winsock2.h>
#include <ws2bth.h>
#include <windows.h>
#include <bluetoothapis.h>
#include "transport.hpp"
#include <chrono>
#include <cctype>
#include <cwchar>
#include <utility>
namespace {
constexpr GUID sync_service={0xd6a56f80,0x88f8,0x11e3,{0xba,0xa8,0x08,0x00,0x20,0x0c,0x9a,0x66}};
BTH_ADDR find_board(std::string text){
 if(!text.empty()){std::string digits;for(unsigned char ch:text){if(std::isxdigit(ch))digits+=char(ch);else if(ch!=':'&&ch!='-'&&ch!=' ')return 0;}if(digits.size()!=12)return 0;try{return std::stoull(digits,nullptr,16);}catch(...){return 0;}}
 BLUETOOTH_DEVICE_SEARCH_PARAMS p{};p.dwSize=sizeof(p);p.fReturnAuthenticated=TRUE;p.fReturnRemembered=TRUE;p.fReturnConnected=TRUE;p.fReturnUnknown=FALSE;p.fIssueInquiry=FALSE;
 BLUETOOTH_DEVICE_INFO d{};d.dwSize=sizeof(d);auto h=BluetoothFindFirstDevice(&p,&d);if(!h)return 0;BTH_ADDR address=0;bool many=false;
 do{if(_wcsicmp(d.szName,L"Sync")==0){if(address!=0&&address!=d.Address.ullLong)many=true;address=d.Address.ullLong;}}while(BluetoothFindNextDevice(h,&d));BluetoothFindDeviceClose(h);return many?0:address;
}
bool writable(SOCKET s,int ms){fd_set f;FD_ZERO(&f);FD_SET(s,&f);timeval tv{ms/1000,(ms%1000)*1000};return select(0,nullptr,&f,nullptr,&tv)>0;}
bool send_all(SOCKET s,const std::vector<uint8_t>&v,std::atomic<bool>&stop){size_t pos=0;for(int tries=0;pos<v.size()&&!stop&&tries<20;++tries){int n=send(s,reinterpret_cast<const char*>(v.data()+pos),int(v.size()-pos),0);if(n>0)pos+=size_t(n);else if(n==SOCKET_ERROR&&WSAGetLastError()==WSAEWOULDBLOCK)writable(s,100);else return false;}return pos==v.size();}
}
void BluetoothInput::start(std::string address,Receive receive,Status status){
 stop();stop_=false;
 thread_=std::thread([this,address=std::move(address),receive=std::move(receive),status=std::move(status)]() mutable {
  WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w)!=0){status("Winsock startup failed");return;}
  auto cleanup=[&](SOCKET s){if(s!=INVALID_SOCKET)closesocket(s);WSACleanup();};
  auto addr=find_board(address);if(!addr){status("No single paired Sync device found; pair in Windows or specify address");cleanup(INVALID_SOCKET);return;}
  SOCKET s=socket(AF_BTH,SOCK_STREAM,BTHPROTO_RFCOMM);if(s==INVALID_SOCKET){status("Bluetooth socket error "+std::to_string(WSAGetLastError()));cleanup(s);return;}
  u_long nonblocking=1;ioctlsocket(s,FIONBIO,&nonblocking);
  SOCKADDR_BTH remote{};remote.addressFamily=AF_BTH;remote.btAddr=addr;remote.serviceClassId=sync_service;remote.port=0;
  status("Connecting to paired Sync (HID over SPP)");
  int rv=connect(s,reinterpret_cast<SOCKADDR*>(&remote),sizeof(remote));if(rv==SOCKET_ERROR){
    int e=WSAGetLastError();if(e!=WSAEWOULDBLOCK&&e!=WSAEINPROGRESS){status("RFCOMM connect failed "+std::to_string(e)+"; close VDC first");cleanup(s);return;}
    bool ready=false;for(int i=0;i<60&&!stop_;++i){if(writable(s,100)){ready=true;break;}}
    if(!ready||stop_){status("RFCOMM connection timed out or stopped");cleanup(s);return;}
    int err=0,len=sizeof(err);if(getsockopt(s,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&err),&len)==SOCKET_ERROR||err){status("RFCOMM connect failed "+std::to_string(err)+"; close VDC first");cleanup(s);return;}
  }
  if(!send_all(s,syncproto::mode(4),stop_)){status("Failed to request capture mode");cleanup(s);return;}
  status("Bluetooth connected; waiting for pen data");syncproto::Decoder decoder;uint8_t buf[4096];bool first=true;
  while(!stop_){fd_set fd;FD_ZERO(&fd);FD_SET(s,&fd);timeval tv{0,150000};int n=select(0,&fd,nullptr,nullptr,&tv);if(n<0)break;if(n==0)continue;int len=recv(s,reinterpret_cast<char*>(buf),sizeof(buf),0);if(len<=0){if(len<0&&WSAGetLastError()==WSAEWOULDBLOCK)continue;break;}
    decoder.feed(buf,size_t(len),[&](syncproto::Report r){if(first){status("Bluetooth capture reports received");first=false;}receive(r);});
  }
  // Release capture mode; neither erase nor save hardware commands are sent.
  if(stop_){std::atomic<bool> finishing{false};send_all(s,syncproto::mode(5),finishing);}
  cleanup(s);status("Bluetooth disconnected ("+std::to_string(decoder.valid)+" reports)");
 });
}

#include <winsock2.h>
#include <ws2bth.h>
#include <windows.h>
#include <bluetoothapis.h>
#include "transport.hpp"
#include "obex-probe.hpp"
#include <chrono>
#include <cctype>
#include <cwchar>
#include <utility>
#include <sstream>
#include <iomanip>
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
void BluetoothInput::start(std::string address,bool verbose,Receive receive,Status status,ConnectionCallback connection){
 stop();stop_=false;
 thread_=std::thread([this,verbose,address=std::move(address),receive=std::move(receive),report_status=std::move(status),connection=std::move(connection)]() mutable {
  reconnect_until_stopped(stop_,retry_,[&](bool quiet_retry,bool&connected){
  auto status=[&](std::string message){if(verbose||!quiet_retry||connected)report_status(std::move(message));};
  ConnectionRun state(connection);
  WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w)!=0){status("Winsock startup failed");return;}
  auto cleanup=[&](SOCKET s){if(s!=INVALID_SOCKET)closesocket(s);WSACleanup();};
  auto addr=find_board(address);if(!addr){status("No single paired Sync device found; pair in Windows or specify address");cleanup(INVALID_SOCKET);return;}
  SOCKET s=socket(AF_BTH,SOCK_STREAM,BTHPROTO_RFCOMM);if(s==INVALID_SOCKET){status("Bluetooth socket error "+std::to_string(WSAGetLastError()));cleanup(s);return;}
  u_long nonblocking=1;ioctlsocket(s,FIONBIO,&nonblocking);
  SOCKADDR_BTH remote{};remote.addressFamily=AF_BTH;remote.btAddr=addr;remote.serviceClassId=sync_service;remote.port=0;
  if(verbose){std::ostringstream msg;msg<<"RFCOMM target 0x"<<std::hex<<addr<<" service d6a56f80-88f8-11e3-baa8-0800200c9a66";status(msg.str());}
  status("Connecting to paired Sync (HID over SPP)");
  int rv=connect(s,reinterpret_cast<SOCKADDR*>(&remote),sizeof(remote));if(rv==SOCKET_ERROR){
    int e=WSAGetLastError();if(e!=WSAEWOULDBLOCK&&e!=WSAEINPROGRESS){status("RFCOMM connect failed "+std::to_string(e)+"");cleanup(s);return;}
    if(verbose)status("RFCOMM connect pending, WSA="+std::to_string(e));
    bool ready=false;for(int i=0;i<200&&!stop_;++i){
      fd_set wr,ex;FD_ZERO(&wr);FD_ZERO(&ex);FD_SET(s,&wr);FD_SET(s,&ex);timeval tv{0,100000};int result=select(0,nullptr,&wr,&ex,&tv);
      if(result==SOCKET_ERROR){status("RFCOMM select failed "+std::to_string(WSAGetLastError()));break;}
      if(result>0){ready=true;if(verbose)status(FD_ISSET(s,&ex)?"RFCOMM connect exception signaled":"RFCOMM writable");break;}
      if(verbose&&i%30==29)status("RFCOMM wait "+std::to_string((i+1)/10)+"s");
    }
    if(!ready||stop_){status("RFCOMM connection timed out or stopped");cleanup(s);return;}
    int err=0,len=sizeof(err);if(getsockopt(s,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&err),&len)==SOCKET_ERROR||err){status("RFCOMM connect failed "+std::to_string(err)+"");cleanup(s);return;}
  }
  if(verbose)status("RFCOMM connected, sending capture mode 4");
  if(!send_all(s,syncproto::mode(4),stop_)){status("Failed to request capture mode");cleanup(s);return;}
  connected=true;state.connected(false);status("Bluetooth connected; waiting for pen data");syncproto::Decoder decoder;uint8_t buf[4096];bool first=true;
  while(!stop_){fd_set fd;FD_ZERO(&fd);FD_SET(s,&fd);timeval tv{0,150000};int n=select(0,&fd,nullptr,nullptr,&tv);if(n<0)break;if(n==0)continue;int len=recv(s,reinterpret_cast<char*>(buf),sizeof(buf),0);if(len<=0){if(len<0&&WSAGetLastError()==WSAEWOULDBLOCK)continue;break;}
    if(verbose){std::ostringstream msg;msg<<"RFCOMM rx len="<<len<<" bytes="<<std::hex<<std::setfill('0');for(int i=0;i<len;++i)msg<<std::setw(2)<<unsigned(buf[i])<<' ';status(msg.str());}
    decoder.feed(buf,size_t(len),[&](syncproto::Report r){if(first){if(verbose)status("Bluetooth capture reports received");first=false;}if(verbose)status("RFCOMM x="+std::to_string(r.x)+" y="+std::to_string(r.y)+" pressure="+std::to_string(r.pressure)+" flags="+std::to_string(r.flags));receive(r);});
  }
  // Release capture mode; neither erase nor save hardware commands are sent.
  if(stop_){std::atomic<bool> finishing{false};send_all(s,syncproto::mode(5),finishing);}
  cleanup(s);status("Bluetooth disconnected ("+std::to_string(decoder.valid)+" valid reports, "+std::to_string(decoder.bad)+" bad CRC/framing)");
  }); // a fresh connection session, with fresh handles and decoder
 });
}

namespace {
constexpr GUID obex_ftp_service={0x00001106,0x0000,0x1000,{0x80,0x00,0x00,0x80,0x5f,0x9b,0x34,0xfb}};
using Deadline=std::chrono::steady_clock::time_point;
bool wait_socket(SOCKET s,bool write,std::atomic<bool>&stop,Deadline until){
 while(!stop&&std::chrono::steady_clock::now()<until){
  fd_set io,errors;FD_ZERO(&io);FD_ZERO(&errors);FD_SET(s,&io);FD_SET(s,&errors);
  timeval tv{0,100000};int n=select(0,write?nullptr:&io,write?&io:nullptr,&errors,&tv);
  if(n<0||FD_ISSET(s,&errors))return false;
  if(n>0&&FD_ISSET(s,&io))return true;
 }
 return false;
}
bool receive_exact(SOCKET s,uint8_t*data,size_t size,std::atomic<bool>&stop,Deadline until){
 size_t off=0;
 while(off<size&&!stop&&std::chrono::steady_clock::now()<until){
  int n=recv(s,reinterpret_cast<char*>(data+off),int(size-off),0);
  if(n>0){off+=size_t(n);continue;}
  if(n==0||WSAGetLastError()!=WSAEWOULDBLOCK)return false;
  if(!wait_socket(s,false,stop,until))return false;
 }
 return off==size;
}
bool receive_obex(SOCKET s,obexdiag::Bytes&packet,std::atomic<bool>&stop){
 auto until=std::chrono::steady_clock::now()+std::chrono::seconds(4);
 uint8_t h[3];if(!receive_exact(s,h,3,stop,until))return false;
 size_t n=obexdiag::be16(h+1);if(n<3||n>obexdiag::max_packet)return false;
 packet.assign(h,h+3);packet.resize(n);return receive_exact(s,packet.data()+3,n-3,stop,until);
}
struct ObexSocket {
 SOCKET s=INVALID_SOCKET;bool winsock=false;
 ~ObexSocket(){if(s!=INVALID_SOCKET)closesocket(s);if(winsock)WSACleanup();}
};
}
void ObexProbe::start(std::string address,BluetoothInput::Status status){
 stop();stop_=false;
 thread_=std::thread([this,address=std::move(address),status=std::move(status)](){
  auto attempt=[&](bool ftp_target,bool empty_name)->bool{
  status(ftp_target?"OBEX capability fallback: FTP target with empty Name header":"OBEX capability diagnostic: default OBEX server, no FTP Target");
  ObexSocket socket;WSADATA w{};
  if(WSAStartup(MAKEWORD(2,2),&w)!=0){status("OBEX capability: Winsock startup failed");return false;}socket.winsock=true;
  const auto addr=find_board(address);if(!addr){status("OBEX capability: no unique paired Sync device found");return false;}
  socket.s=::socket(AF_BTH,SOCK_STREAM,BTHPROTO_RFCOMM);if(socket.s==INVALID_SOCKET){status("OBEX capability: socket error "+std::to_string(WSAGetLastError()));return false;}
  u_long nb=1;ioctlsocket(socket.s,FIONBIO,&nb);
  SOCKADDR_BTH remote{};remote.addressFamily=AF_BTH;remote.btAddr=addr;remote.serviceClassId=obex_ftp_service;remote.port=0;
  int rv=connect(socket.s,reinterpret_cast<SOCKADDR*>(&remote),sizeof(remote));
  if(rv==SOCKET_ERROR){
   int err=WSAGetLastError();
   if(err!=WSAEWOULDBLOCK&&err!=WSAEINPROGRESS){status("OBEX capability: FTP connect failed, Windows error "+std::to_string(err));return false;}
   if(!wait_socket(socket.s,true,stop_,std::chrono::steady_clock::now()+std::chrono::seconds(8))){if(!stop_)status("OBEX capability: FTP connection timed out or rejected");return false;}
   int result=0,len=sizeof(result);if(getsockopt(socket.s,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&result),&len)==SOCKET_ERROR||result){status("OBEX capability: FTP connect failed, Windows error "+std::to_string(result?result:WSAGetLastError()));return false;}
  }
  auto exchange=[&](const obexdiag::Bytes&request,bool is_connect,obexdiag::Response&response){
   if(stop_)return false;
   status("OBEX capability TX "+obexdiag::hex(request));
   if(!send_all(socket.s,request,stop_)){if(!stop_)status("OBEX capability: send failed");return false;}
   obexdiag::Bytes raw;
   if(!receive_obex(socket.s,raw,stop_)){if(!stop_)status("OBEX capability: response absent, incomplete or exceeded packet limit");return false;}
   status("OBEX capability RX "+obexdiag::hex(raw));
   if(!obexdiag::parse(raw,is_connect,response)){status("OBEX capability: invalid response headers");return false;}
   return true;
  };
  obexdiag::Response response;
  if(!exchange(obexdiag::connect_packet(ftp_target),true,response))return false;
  if(response.code!=0xa0){status("OBEX capability: CONNECT not accepted, response "+obexdiag::hex({response.code}));return false;}
  const auto id=response.connection;
  if(!id)status("OBEX capability: no connection ID returned; trying GET without ID");
  obexdiag::Bytes body;
  bool successful=false,continuation=false;
  for(int n=0;n<16&&!stop_;++n){
   if(!exchange(obexdiag::capability_get(id,continuation,empty_name),false,response))break;
   if(response.body.size()>obexdiag::max_body-body.size()){status("OBEX capability: response exceeded 64 KiB limit");break;}
   body.insert(body.end(),response.body.begin(),response.body.end());
   if(response.code==0xa0){successful=true;break;}
   if(response.code!=0x90){status("OBEX capability GET rejected with response "+obexdiag::hex({response.code}));break;}
   continuation=true;
  }
  if(successful){status("OBEX capability GET succeeded, body size="+std::to_string(body.size()));if(body.empty())status("OBEX capability response has no body");else{status("OBEX capability body hex: "+obexdiag::hex(body));status("OBEX capability body text: "+obexdiag::readable_body(body));}}
  else if(!stop_)status("OBEX capability object unavailable (no battery information inferred)");
  if(!stop_){obexdiag::Response closed;exchange(obexdiag::disconnect_packet(id),false,closed);}
  return successful&&!body.empty();
  };
  if(!attempt(false,false)&&!stop_)attempt(true,true);
 });
}

#pragma once
#include <cstdint>
#include <vector>
#include <optional>
#include <string>
#include <cstddef>
namespace obexdiag {
using Bytes=std::vector<uint8_t>;
constexpr size_t max_packet=4095,max_body=65536;
inline uint16_t be16(const uint8_t*p){return uint16_t((uint16_t(p[0])<<8)|p[1]);}
inline uint32_t be32(const uint8_t*p){return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
inline void put16(Bytes&b,uint16_t v){b.push_back(uint8_t(v>>8));b.push_back(uint8_t(v));}
inline void put32(Bytes&b,uint32_t v){for(int shift:{24,16,8,0})b.push_back(uint8_t(v>>shift));}
inline void finish(Bytes&b){b[1]=uint8_t(b.size()>>8);b[2]=uint8_t(b.size());}
inline void header(Bytes&b,uint8_t id,const uint8_t*p,size_t n){b.push_back(id);put16(b,uint16_t(n+3));b.insert(b.end(),p,p+n);}
inline void connection_header(Bytes&b,std::optional<uint32_t> id){if(id){b.push_back(0xcb);put32(b,*id);}}
// Standard OBEX FTP target as published in the Sync manufacturer's SDK.
inline Bytes connect_packet(bool ftp_target=true){
 const uint8_t target[]={0xf9,0xec,0x7b,0xc4,0x95,0x3c,0x11,0xd2,0x98,0x4e,0x52,0x54,0x00,0xdc,0x9e,0x09};
 Bytes b{0x80,0,0,0x10,0x00,0x0f,0xff};if(ftp_target)header(b,0x46,target,sizeof(target));finish(b);return b;
}
inline Bytes capability_get(std::optional<uint32_t> id,bool continuation=false,bool empty_name=false){
 Bytes b{0x83,0,0};connection_header(b,id);
 // Read ONLY the capability object, never request a file name or folder.
 if(!continuation){if(empty_name){b.push_back(0x01);put16(b,3);}const char type[]="x-obex/capability";header(b,0x42,reinterpret_cast<const uint8_t*>(type),sizeof(type));}
 finish(b);return b;
}
inline Bytes disconnect_packet(std::optional<uint32_t> id){Bytes b{0x81,0,0};connection_header(b,id);finish(b);return b;}
struct Response {uint8_t code=0;std::optional<uint32_t> connection;Bytes body;};
inline bool parse(const Bytes&b,bool connect,Response&out){
 if(b.size()<3||b.size()>max_packet||be16(b.data()+1)!=b.size())return false;
 out=Response{};out.code=b[0];
 // Only successful CONNECT has the version/flags/max-packet prefix.
 size_t pos=connect&&out.code==0xa0?7:3;if(pos>b.size())return false;
 while(pos<b.size()){
  uint8_t id=b[pos];size_t kind=id>>6,n=0;
  if(kind<=1){
   if(b.size()-pos<3)return false;n=be16(b.data()+pos+1);
   if(n<3||n>b.size()-pos)return false;
   if(id==0x48||id==0x49){if(n-3>max_body-out.body.size())return false;out.body.insert(out.body.end(),b.begin()+pos+3,b.begin()+pos+n);}
  }else if(kind==2){n=2;if(n>b.size()-pos)return false;}
  else{n=5;if(n>b.size()-pos)return false;if(id==0xcb)out.connection=be32(b.data()+pos+1);}
  pos+=n;
 }
 return true;
}
inline std::string hex(const Bytes&b){
 constexpr char digits[]="0123456789abcdef";std::string s;s.reserve(b.size()*3);
 for(auto c:b){if(!s.empty())s+=' ';s+=digits[c>>4];s+=digits[c&15];}return s;
}
inline std::string readable_body(const Bytes&b){
 // Preserve textual XML; escape other control bytes in the human-readable
 // line. The separate hex dump retains every byte exactly.
 std::string result;constexpr char digits[]="0123456789abcdef";
 for(auto c:b){if(c==10||c==13||c==9||c>=32&&c!=127)result+=char(c);else{result+="\\x";result+=digits[c>>4];result+=digits[c&15];}}
 return result;
}
}

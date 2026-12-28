#pragma once
#include <functional>
#include <utility>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
enum class ConnectionState {Disconnected,Connecting,Bluetooth,Usb};
using ConnectionCallback=std::function<void(ConnectionState)>;
// Every worker exit, including early failure and cancellation, turns the
// indicator off. The state is independent of diagnostic log wording.
class ConnectionRun {
 ConnectionCallback notify_;
public:
 explicit ConnectionRun(ConnectionCallback cb):notify_(std::move(cb)){notify_(ConnectionState::Connecting);}
 ~ConnectionRun(){notify_(ConnectionState::Disconnected);}
 void connected(bool usb){notify_(usb?ConnectionState::Usb:ConnectionState::Bluetooth);}
 ConnectionRun(const ConnectionRun&)=delete;
 ConnectionRun&operator=(const ConnectionRun&)=delete;
};

// User-facing messages are based on actual session transitions, not technical
// HID error strings. Failed retries are intentionally quiet after the first.
struct ConnectionLog {
 ConnectionState active=ConnectionState::Disconnected;
 bool connected_before=false,waiting_for_input=false,unavailable_reported=false;
 void reset(){*this=ConnectionLog{};}
 static const char* name(ConnectionState state){return state==ConnectionState::Usb?"USB":"Bluetooth";}
 std::string transition(ConnectionState state,bool stopping=false){
  if(stopping){active=ConnectionState::Disconnected;waiting_for_input=false;return {};}
  if(state==ConnectionState::Connecting)return {};
  if(state==ConnectionState::Bluetooth||state==ConnectionState::Usb){
   if(active==state)return {};
   active=state;waiting_for_input=true;unavailable_reported=false;
   std::string msg=std::string(name(state))+(connected_before?" reconnected":" connected");
   connected_before=true;return msg;
  }
  if(active==ConnectionState::Bluetooth||active==ConnectionState::Usb){
   std::string msg=std::string(name(active))+" connection lost. Reconnecting automatically...";
   active=ConnectionState::Disconnected;waiting_for_input=false;unavailable_reported=true;return msg;
  }
  if(!unavailable_reported){unavailable_reported=true;return "Boogieboard not available. Retrying automatically...";}
  return {};
 }
 bool ready(){
  if(!waiting_for_input||active==ConnectionState::Disconnected)return false;
  waiting_for_input=false;return true;
 }
};

// An interruptible backoff, used only once an input session has ended.
// Manual Disconnect and source destruction cancel it immediately.
class RetryWait {
 std::mutex mutex_;
 std::condition_variable cv_;
public:
 void cancel(std::atomic<bool>&stop){
  {std::lock_guard<std::mutex>lock(mutex_);stop=true;}
  cv_.notify_all();
 }
 bool wait(std::atomic<bool>&stop,std::chrono::milliseconds delay=std::chrono::seconds(3)){
  std::unique_lock<std::mutex>lock(mutex_);
  return !cv_.wait_for(lock,delay,[&]{return stop.load();});
 }
};
template<class Attempt>
void reconnect_until_stopped(std::atomic<bool>&stop,RetryWait&retry,Attempt&&attempt,
                             std::chrono::milliseconds delay=std::chrono::seconds(3)){
 bool quiet=false;
 while(!stop.load()){
  bool connected=false;
  // A session owns all its handles and lasts until the hardware is lost.
  attempt(quiet,connected);
  quiet=!connected;
  if(!retry.wait(stop,delay))break;
 }
}

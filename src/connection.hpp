#pragma once
#include <functional>
#include <utility>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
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

#pragma once
#include <functional>
#include <utility>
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

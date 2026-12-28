#pragma once
#include "protocol.hpp"
#include "connection.hpp"
#include <atomic>
#include <functional>
#include <string>
#include <thread>
class BluetoothInput {
 std::atomic<bool> stop_{false};
 std::thread thread_;
 RetryWait retry_;
public:
 using Receive=std::function<void(syncproto::Report)>;
 using Status=std::function<void(std::string)>;
 ~BluetoothInput(){stop();}
 void start(std::string address, bool verbose, Receive receive, Status status, ConnectionCallback connection);
 void stop(){retry_.cancel(stop_);if(thread_.joinable())thread_.join();}
};
class HidInput {
 std::atomic<bool> stop_{false};
 std::thread thread_;
 RetryWait retry_;
public:
 using Receive=std::function<void(ink::Sample,uint8_t)>;
 using Status=BluetoothInput::Status;
 ~HidInput(){stop();}
 void start(bool usb,bool verbose,bool request_capture,double pressure_max,Receive receive,Status status, ConnectionCallback connection);
 void stop(){retry_.cancel(stop_);if(thread_.joinable())thread_.join();}
};

class ObexProbe {
 std::atomic<bool> stop_{false};
 std::thread thread_;
public:
 ~ObexProbe(){stop();}
 void start(std::string address,BluetoothInput::Status status);
 void stop(){stop_=true;if(thread_.joinable())thread_.join();}
};

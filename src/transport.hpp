#pragma once
#include "protocol.hpp"
#include <atomic>
#include <functional>
#include <string>
#include <thread>
class BluetoothInput {
 std::atomic<bool> stop_{false};
 std::thread thread_;
public:
 using Receive=std::function<void(syncproto::Report)>;
 using Status=std::function<void(std::string)>;
 ~BluetoothInput(){stop();}
 void start(std::string address, Receive receive, Status status);
 void stop(){stop_=true;if(thread_.joinable())thread_.join();}
};

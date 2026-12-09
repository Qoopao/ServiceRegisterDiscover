#pragma once

#include "kv_type.h"
#include <vector>
#include <unordered_map>
#include <memory>
#include <functional>

namespace kvdiscovery{

using WatchCallBack = function<void(const WatchEvent&)>;

class IWatchHandler{
public:
    IWatchHandler() = default;
    virtual ~IWatchHandler() = default;
    
    virtual Result<void> Cancel() = 0;
};

class IDiscovery{
public:
    IDiscovery() = default;
    virtual ~IDiscovery() = default;

    // 一次性获取指定服务的全部存活实例
    virtual Result<vector<ServiceInstance>> GetInstances(const string& service_name) = 0;

    // 精确查询单个实例
    virtual Result<ServiceInstance> GetSpecificInstance(const string& service_name, const string& instance_id) = 0;

    // 全量拉取，统筹主体需要用
    virtual Result<std::unordered_map<string, vector<ServiceInstance>>> GetAllServices() = 0;

    // 监听单个服务
    virtual Result<shared_ptr<IWatchHandler>> WatchService(const string& service_name, WatchCallBack cb, bool replay_exist = true) = 0;

    // 全量监听
    virtual Result<shared_ptr<IWatchHandler>> WatchAll(WatchCallBack cb, bool replay_exist = true) = 0;
};


}
#pragma once

#include <string>
#include <unordered_map>

using namespace std;

namespace kvdiscovery{

// 服务实例信息
struct ServiceInstance
{
    string service_name;    // 服务名
    string instance_id;     // 服务实例id
    string ip;
    u_int16_t port;
    int weight;
    unordered_map<string, string> metadata;
};

// 事件类型
enum class EventType{
    PUT,        // 新增或更新
    DELETE      // 删除
};

// 结果码
enum class StatusCode{
    OK = 0,
    NOT_FOUND,
    TIMEOUT,
    CONNECTION_ERROR,
    INVALID_ARG,
    UNKNOWN
};

struct WatchEvent{
    EventType type;
    string key;
    string value;
    ServiceInstance instance;
};

template<typename T>
struct Result {
    StatusCode code = StatusCode::OK;
    string message;
    T value{};
    bool ok() const {
        return code == StatusCode::OK;
    }    
};
    
template<>
struct Result<void>{
    StatusCode code = StatusCode::OK;
    string message;
    bool ok() const {
        return code == StatusCode::OK;
    }
};


}
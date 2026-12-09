#pragma once

#include "kv_type.h"
#include "kv_codec.h"
#include <memory>

using namespace std;

namespace kvdiscovery{

class ILease{
public:
    ILease() = default;
    ~ILease() = default;

    virtual uint64_t id() const = 0;

    // 主动续约一次
    virtual Result<void> Renew() = 0;

    // 取消续约，优雅下线
    virtual Result<void> Revoke() = 0;
};

class IRegistry{
public:
    IRegistry() = default;
    ~IRegistry() = default;

    // 申请一个带TTL的租约
    virtual Result<shared_ptr<ILease>> GrantLease(uint16_t seconds) = 0;
    
    // 注册
    virtual Result<void> Register(const ServiceInstance& inst, shared_ptr<ILease> lease) = 0;

    // 更新实例信息
    virtual Result<void> UpdateInstance(const ServiceInstance& inst) = 0;

    // 主动注销
    virtual Result<void> DeRegister(const string& service_name, const string& instance_id) = 0;


    // 如果具体实现不提供后台保活
    virtual Result<void> StartKeepAlive(shared_ptr<ILease> lease) = 0;
    virtual Result<void> StopKeepAlive(shared_ptr<ILease> lease) = 0;

};


}
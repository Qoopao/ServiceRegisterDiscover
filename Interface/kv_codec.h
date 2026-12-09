#pragma once

#include <string>
#include "kv_type.h"

using namespace std;

namespace kvdiscovery{

class IKeyCodec
{
public:
    IKeyCodec() = default;
    virtual ~IKeyCodec() = default;

    // 生成服务实例的key: /{base_path}/{service_name}/{instance_id}
    virtual string MakeInstanceKey(const string& service_name, const string& instance_id) const = 0;

    // 生成服务的prefix: /{base_path}/{service_name}
    virtual string MakeServicePrefix(const string& service_name) const = 0;
    
    // 从key中获得service_name, instance_id
    virtual bool ParseInstanceKey(const string& key, string& service_name, string& instance_id) const = 0;
};

class IValueCodec
{
public:
    IValueCodec() = default;
    virtual ~IValueCodec() = default;
    
    virtual string Encode(const ServiceInstance& inst) const = 0;
    virtual bool Decode(const string& in, ServiceInstance& out) const = 0;
};

}




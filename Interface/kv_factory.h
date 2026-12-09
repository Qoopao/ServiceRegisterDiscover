#pragma once

#include <string>
#include <memory>
#include "kv_register.h"
#include "kv_discovery.h"

namespace kvdiscovery{

struct Kv_config
{
    string endpoints;
    string base_path;
    uint16_t default_ttl_second = 20;
    uint16_t connect_timeout_ms = 3000;
    unordered_map<string, string> extra;
};

class IFactory{
public:
    IFactory() = default;
    virtual ~IFactory() = default;

    virtual unique_ptr<IRegistry> CreateRegistry(const Kv_config& cfg) = 0;
    virtual unique_ptr<IDiscovery> CreateDiscovery(const Kv_config& cfg) = 0;
    virtual shared_ptr<IKeyCodec> CreateKeyCodec(const Kv_config& cfg) = 0;
    virtual shared_ptr<IValueCodec> CreateValueCodec(const Kv_config& cfg) = 0;
};


}
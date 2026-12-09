#pragma once

#include "Interface/kv_register.h"
#include "Interface/kv_discovery.h"
#include "Interface/kv_factory.h"
#include <memory>
#include <etcd/KeepAlive.hpp>

using namespace std;

namespace kvdiscovery{

class EtcdKeyCodec : public IKeyCodec
{
public:
    explicit EtcdKeyCodec(string base_path);
    string MakeInstanceKey(const string& svc, const string& inst) const override;
    string MakeServicePrefix(const string& svc) const override;
    bool ParseInstanceKey(const string& key, string& svc, string& inst) const override;
private:
    string _base_path;
};

class EtcdValueCodec : public IValueCodec {
public:
    string Encode(const ServiceInstance& inst) const override;
    bool Decode(const string& in, ServiceInstance& out) const override;
};

class EtcdLease : public ILease {
public:
    explicit EtcdLease(shared_ptr<etcd::KeepAlive> ka);
    uint64_t id() const override;
    Result<void> Renew() override;
    Result<void> Revoke() override;
private:
    shared_ptr<etcd::KeepAlive> _keepalive;
    uint64_t _id;
};

class EtcdServiceRegistry : public IRegistry {
public:
    EtcdServiceRegistry(string endpoints, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec);
    Result<shared_ptr<ILease>> GrantLease(uint16_t ttl_seconds) override;
    Result<void> Register(const ServiceInstance& inst, shared_ptr<ILease> lease) override;
    Result<void> UpdateInstance(const ServiceInstance& inst) override;
    Result<void> DeRegister(const string& svc, const string& inst) override;
    Result<void> StartKeepAlive(shared_ptr<ILease> lease) override;
    Result<void> StopKeepAlive(shared_ptr<ILease> lease) override;
private:
    shared_ptr<etcd::Client> _client;
    shared_ptr<IKeyCodec> _key_codec;
    shared_ptr<IValueCodec> _val_codec;
};

class EtcdWatchHandler : public IWatchHandler {
public:
    EtcdWatchHandler(shared_ptr<etcd::Client> client, string prefix, WatchCallBack cb, bool recursive, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec);
    Result<void> Cancel() override;
private:
    shared_ptr<etcd::Watcher> CreateWatcher();
    void OnEvent(const etcd::Response& resp);
    shared_ptr<etcd::Client> _client;
    string _prefix;
    WatchCallBack _cb;
    bool _recursive;
    atomic<bool> _running;
    mutex _mtx;
    shared_ptr<etcd::Watcher> _watcher;
    shared_ptr<IKeyCodec> _key_codec;
    shared_ptr<IValueCodec> _val_codec;
};

class EtcdServiceDiscovery : public IDiscovery {
public:
    EtcdServiceDiscovery(string endpoints, string base_path, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec);
    Result<vector<ServiceInstance>> GetInstances(const string& svc) override;
    Result<ServiceInstance> GetSpecificInstance(const string& svc, const string& inst) override;
    Result<unordered_map<string, vector<ServiceInstance>>> GetAllServices() override;
    Result<shared_ptr<IWatchHandler>> WatchService(const string& svc, WatchCallBack cb, bool replay_existing) override;
    Result<shared_ptr<IWatchHandler>> WatchAll(WatchCallBack cb, bool replay_exist) override;
private:
    shared_ptr<etcd::Client> _client;
    string _base_path;
    shared_ptr<IKeyCodec> _key_codec;
    shared_ptr<IValueCodec> _val_codec;
};

// 工厂函数声明
unique_ptr<IFactory> CreateEtcdFactory();

}
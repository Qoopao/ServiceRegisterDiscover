#include "etcd_impl.h"
#include <nlohmann/json.hpp>
#include <etcd/Client.hpp>
#include <etcd/Watcher.hpp>
#include <etcd/KeepAlive.hpp>
#include <etcd/Response.hpp>
#include <thread>
#include <chrono>

namespace kvdiscovery{

// ---------------- EtcdKeyCodec ----------------
EtcdKeyCodec::EtcdKeyCodec(string base_path) : _base_path(move(base_path)) {}

string EtcdKeyCodec::MakeInstanceKey(const string& svc, const string& inst) const {
    return _base_path + "/" + svc + "/" + inst; 
}

string EtcdKeyCodec::MakeServicePrefix(const string& svc) const {
    return _base_path + "/" + svc + "/";
}

bool EtcdKeyCodec::ParseInstanceKey(const string& key, string& svc, string& inst) const {
    // 从key里面解析服务名和实例id
    // /{base_path}/{service_name}/{instance_id}
    string prefix = _base_path + "/";
    if(key.rfind(prefix) != 0){
        return false;
    }
    string rest = key.substr(prefix.size());
    size_t slash = rest.find("/");
    if(slash == string::npos){
        return false;
    }
    svc = rest.substr(0, slash);
    inst = rest.substr(slash+1);
    return !svc.empty() && !inst.empty();
}

// ---------------- EtcdValueCodec ----------------
string EtcdValueCodec::Encode(const ServiceInstance& inst) const{
    try{
        nlohmann::json jsonObj;
        jsonObj["ip"] = inst.ip;
        jsonObj["port"] = inst.port;
        jsonObj["weight"] = inst.weight;
        jsonObj["metadata"] = inst.metadata;
        return jsonObj.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }catch(const exception& e){
        return {};
    }
}

bool EtcdValueCodec::Decode(const string& in, ServiceInstance& out) const {
    try {
        nlohmann::json jsonObj = nlohmann::json::parse(in);
        out.ip = jsonObj.value("ip", string{});
        out.port = static_cast<uint16_t>(jsonObj.value("port", 0));
        out.weight = jsonObj.value("weight", 100);
        out.metadata.clear();
        if (jsonObj.contains("metadata") && jsonObj["metadata"].is_object()) {
            for (auto& [k, v] : jsonObj["metadata"].items())
                out.metadata[k] = v.get<string>();
        }
        return !out.ip.empty() && out.port != 0;
    } catch (const exception& e) {
        return false;
    }
}

// ---------------- EtcdLease ----------------
EtcdLease::EtcdLease(shared_ptr<etcd::KeepAlive> ka) : _keepalive(move(ka)), _id(_keepalive->Lease()) {}

uint64_t EtcdLease::id() const { return _id; }

Result<void> EtcdLease::Renew() { return {}; } // KeepAlive 后台自动续约

Result<void> EtcdLease::Revoke() {
    _keepalive->Cancel();
    return {};
}

// ---------------- EtcdServiceRegistry ----------------
EtcdServiceRegistry::EtcdServiceRegistry(string endpoints, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec)
    : _client(make_shared<etcd::Client>(move(endpoints))), _key_codec(move(key_codec)), _val_codec(move(val_codec)) {}

Result<shared_ptr<ILease>> EtcdServiceRegistry::GrantLease(uint16_t ttl_seconds) {
    try {
        auto ka = _client->leasekeepalive(static_cast<int>(ttl_seconds)).get();
        if(!ka){
            return {StatusCode::CONNECTION_ERROR, "keepalive null", nullptr};
        }
        return {StatusCode::OK, "", make_shared<EtcdLease>(ka)};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what(), nullptr};
    }
}

Result<void> EtcdServiceRegistry::Register(const ServiceInstance& inst, shared_ptr<ILease> lease) {
    try {
        if (inst.service_name.empty() || inst.instance_id.empty() || inst.ip.empty() || inst.port == 0) {
            return {StatusCode::INVALID_ARG, "invalid instance fields"};
        }
        if(!lease){
            return {StatusCode::INVALID_ARG, "lease null"};
        }
        string key = _key_codec->MakeInstanceKey(inst.service_name, inst.instance_id);
        string val = _val_codec->Encode(inst);
        uint64_t lid = lease->id();
        auto resp = _client->put(key, val, lid).get();
        if(!resp.is_ok()){
            return {StatusCode::CONNECTION_ERROR, resp.error_message()};
        }
        return {StatusCode::OK, ""};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what()};
    }
}

Result<void> EtcdServiceRegistry::UpdateInstance(const ServiceInstance& inst) {
    try {
        if (inst.service_name.empty() || inst.instance_id.empty() || inst.ip.empty() || inst.port == 0) {
            return {StatusCode::INVALID_ARG, "invalid instance fields"};
        }
        string key = _key_codec->MakeInstanceKey(inst.service_name, inst.instance_id);
        auto resp = _client->put(key, _val_codec->Encode(inst)).get();
        if (!resp.is_ok()){
            return {StatusCode::CONNECTION_ERROR, resp.error_message()};
        }
        return {StatusCode::OK, ""};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what()};
    }
}

Result<void> EtcdServiceRegistry::DeRegister(const string& svc, const string& inst) {
    try {
        string key = _key_codec->MakeInstanceKey(svc, inst);
        auto resp = _client->rm(key).get();
        if (!resp.is_ok()){
            return {StatusCode::NOT_FOUND, resp.error_message()};
        }
        return {StatusCode::OK, ""};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what()};
    }
}

Result<void> EtcdServiceRegistry::StartKeepAlive(shared_ptr<ILease>) { return {}; }

Result<void> EtcdServiceRegistry::StopKeepAlive(shared_ptr<ILease> lease) {
    if(lease){
        lease->Revoke();
    }
    return {StatusCode::OK, ""};
}

// ---------------- EtcdWatchHandler ----------------
EtcdWatchHandler::EtcdWatchHandler(shared_ptr<etcd::Client> client, string prefix, WatchCallBack cb, bool recursive, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec)
    : _client(move(client)), _prefix(move(prefix)), _cb(move(cb)), _recursive(recursive), _running(true), _key_codec(move(key_codec)), _val_codec(move(val_codec)) {
    _watcher = CreateWatcher();
}

shared_ptr<etcd::Watcher> EtcdWatchHandler::CreateWatcher() {
    auto watcher = make_shared<etcd::Watcher>(*_client, _prefix, [this](const etcd::Response& resp){
        OnEvent(resp);
    }, _recursive);

    // 回调必须符合etcd要求的签名
    watcher->Wait([this](bool cancelled) {
        // 如果是主动断开，则不处理
        if (cancelled || !_running){
            return;
        } 
        // 否则是异常断开，重连
        for (int cnt = 0; cnt < 5; ++cnt) {
            this_thread::sleep_for(chrono::seconds(1 << cnt));
            lock_guard<mutex> lk(_mtx);
            if (!_running){
                return;
            }    // 用户已取消，停止重试

            try {
                _watcher = CreateWatcher();   // 成功创建
                return;                        // ← 关键：成功必须退出，不能继续循环
            } catch (const exception& e) {
                // 创建失败
            }
        }

    });
    return watcher;
}

void EtcdWatchHandler::OnEvent(const etcd::Response& resp) {
    if (!resp.is_ok()){
        return;
    } 
    for (const auto& ev : resp.events()) {
        WatchEvent we;
        if (ev.event_type() == etcd::Event::EventType::PUT) {
            we.type = EventType::PUT;
            we.key = ev.kv().key();
            we.value = ev.kv().as_string();
        } else if (ev.event_type() == etcd::Event::EventType::DELETE_) {
            we.type = EventType::DELETE;
            we.key = ev.prev_kv().key();
            we.value = ev.prev_kv().as_string();
        } else{
            continue;
        } 

        if (_val_codec && _val_codec->Decode(we.value, we.instance) && _key_codec) {
            _key_codec->ParseInstanceKey(we.key, we.instance.service_name, we.instance.instance_id);
        }
        if (_cb){
            _cb(we);
        } 
    }
}

Result<void> EtcdWatchHandler::Cancel() {
    _running = false;
    if (_watcher){
        _watcher->Cancel();
    } 
    return {StatusCode::OK, ""};
}

// ---------------- EtcdServiceDiscovery ----------------
EtcdServiceDiscovery::EtcdServiceDiscovery(string endpoints, string base_path, shared_ptr<IKeyCodec> key_codec, shared_ptr<IValueCodec> val_codec)
    : _client(make_shared<etcd::Client>(move(endpoints))), _base_path(move(base_path)), _key_codec(move(key_codec)), _val_codec(move(val_codec)) {}

Result<vector<ServiceInstance>> EtcdServiceDiscovery::GetInstances(const string& svc) {
    try {
        string prefix = _key_codec->MakeServicePrefix(svc);
        auto resp = _client->ls(prefix).get();
        if (!resp.is_ok()){
            return {StatusCode::CONNECTION_ERROR, resp.error_message()};
        }
            
        vector<ServiceInstance> out;
        for (int i = 0; i < resp.keys().size(); ++i) {
            ServiceInstance inst;
            if (!_val_codec->Decode(resp.value(i).as_string(), inst)){
                continue;
            }
            _key_codec->ParseInstanceKey(resp.key(i), inst.service_name, inst.instance_id);
            out.push_back(move(inst));
        }
        return {StatusCode::OK, "", move(out)};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what(), {}};
    }
}

Result<ServiceInstance> EtcdServiceDiscovery::GetSpecificInstance(const string& svc, const string& inst) {
    try {
        string key = _key_codec->MakeInstanceKey(svc, inst);
        auto resp = _client->get(key).get();
        if (!resp.is_ok()){
            return {StatusCode::NOT_FOUND, resp.error_message(), {}};
        }
        ServiceInstance out;
        if (!_val_codec->Decode(resp.value().as_string(), out)){
            return {StatusCode::INVALID_ARG, "decode failed", {}};
        }
            
        _key_codec->ParseInstanceKey(resp.key(0), out.service_name, out.instance_id);
        return {StatusCode::OK, "", move(out)};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what(), {}};
    }
}

Result<unordered_map<string, vector<ServiceInstance>>> EtcdServiceDiscovery::GetAllServices() {
    try {
        auto resp = _client->ls(_base_path, true).get();
        if (!resp.is_ok()){
            return {StatusCode::CONNECTION_ERROR, resp.error_message(), {}};
        }
            
        unordered_map<string, vector<ServiceInstance>> out;
        for (int i = 0; i < resp.keys().size(); ++i) {
            ServiceInstance inst;
            if (!_val_codec->Decode(resp.value(i).as_string(), inst)){
                continue;
            } 
            string svc, iid;
            if (!_key_codec->ParseInstanceKey(resp.key(i), svc, iid)){
                continue;
            }
            inst.service_name = svc;
            inst.instance_id = iid;
            out[svc].push_back(move(inst));
        }
        return {StatusCode::OK, "", move(out)};
    } catch (const exception& e) {
        return {StatusCode::CONNECTION_ERROR, e.what(), {}};
    }
}

Result<shared_ptr<IWatchHandler>> EtcdServiceDiscovery::WatchService(const string& svc, WatchCallBack cb, bool replay_existing) {
    string prefix = _key_codec->MakeServicePrefix(svc);
    if (replay_existing) {
        try {
            auto snap = _client->ls(prefix).get();
            if (snap.is_ok()) {
                for (int i = 0; i < snap.keys().size(); ++i) {
                    WatchEvent ev;
                    ev.type = EventType::PUT;
                    ev.key = snap.key(i);
                    ev.value = snap.value(i).as_string();
                    if (_val_codec->Decode(ev.value, ev.instance)){
                        _key_codec->ParseInstanceKey(ev.key, ev.instance.service_name, ev.instance.instance_id);
                    }
                    if (cb){
                        cb(ev);
                    }
                }
            }
        } catch (const exception& e) {
            return {StatusCode::CONNECTION_ERROR, e.what(), nullptr};
        }
    }
    auto handle = make_shared<EtcdWatchHandler>(_client, prefix, cb, true, _key_codec, _val_codec);
    return {StatusCode::OK, "", handle};
}

Result<shared_ptr<IWatchHandler>> EtcdServiceDiscovery::WatchAll(WatchCallBack cb, bool replay_exist) {
    if (replay_exist) {
        try {
            auto snap = _client->ls(_base_path, true).get();
            if (snap.is_ok()) {
                for (int i = 0; i < snap.keys().size(); ++i) {
                    WatchEvent ev;
                    ev.type = EventType::PUT;
                    ev.key = snap.key(i);
                    ev.value = snap.value(i).as_string();
                    if (_val_codec->Decode(ev.value, ev.instance)){
                        _key_codec->ParseInstanceKey(ev.key, ev.instance.service_name, ev.instance.instance_id);
                    } 
                    if (cb){
                        cb(ev);
                    }
                }
            }
        } catch (const exception& e) {
            return {StatusCode::CONNECTION_ERROR, e.what(), nullptr};
        }
    }
    auto handle = make_shared<EtcdWatchHandler>(_client, _base_path, cb, true, _key_codec, _val_codec);
    return {StatusCode::OK, "", handle};
}

// ================= 工厂实现 =================
class EtcdFactory : public IFactory {
public:
    unique_ptr<IRegistry> CreateRegistry(const Kv_config& cfg) override {
        return make_unique<EtcdServiceRegistry>(cfg.endpoints, make_shared<EtcdKeyCodec>(cfg.base_path), make_shared<EtcdValueCodec>());
    }
    unique_ptr<IDiscovery> CreateDiscovery(const Kv_config& cfg) override {
        return make_unique<EtcdServiceDiscovery>(cfg.endpoints, cfg.base_path, make_shared<EtcdKeyCodec>(cfg.base_path), make_shared<EtcdValueCodec>());
    }
    shared_ptr<IKeyCodec> CreateKeyCodec(const Kv_config& cfg) override {
        return make_shared<EtcdKeyCodec>(cfg.base_path);
    }
    shared_ptr<IValueCodec> CreateValueCodec(const Kv_config&) override {
        return make_shared<EtcdValueCodec>();
    }
};

unique_ptr<IFactory> CreateEtcdFactory() {
    return make_unique<EtcdFactory>();
}

}
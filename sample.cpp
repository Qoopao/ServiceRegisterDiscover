#include "Interface/kv_factory.h"
#include "Interface/kv_type.h"
#include "Impl/Etcd/etcd_impl.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <map>
#include <mutex>
#include <atomic>

using namespace kvdiscovery;

// ---------------- Provider：注册实例 + 保活 ----------------
void RunProvider(std::unique_ptr<IFactory> factory, const Kv_config& cfg) {
    auto registry = factory->CreateRegistry(cfg);

    ServiceInstance inst;
    inst.service_name = "user-service";
    inst.instance_id  = "inst-001";
    inst.ip   = "10.0.0.1";
    inst.port = 8080;
    inst.metadata["version"] = "v1";

    // 1. 申请 20 秒租约（KeepAlive 后台自动续约）
    auto lease_res = registry->GrantLease(cfg.default_ttl_second);
    if (!lease_res.ok()) {
        std::cerr << "[provider] GrantLease failed: " << lease_res.message << "\n";
        return;
    }
    auto lease = lease_res.value;

    // 2. 注册：写入 key 并绑定租约
    auto reg_res = registry->Register(inst, lease);
    if (!reg_res.ok()) {
        std::cerr << "[provider] Register failed: " << reg_res.message << "\n";
        return;
    }
    std::cout << "[provider] registered " << inst.instance_id
              << " with lease " << lease->id() << "\n";

    // 3. 模拟业务运行 30 秒
    // std::this_thread::sleep_for(std::chrono::seconds(30));
    while (true) { std::this_thread::sleep_for(5s); }

    // 4. 优雅下线：先删 key，再撤销租约
    // registry->DeRegister(inst.service_name, inst.instance_id);
    // lease->Revoke();
    std::cout << "[provider] deregistered and lease revoked\n";
}

// ---------------- Consumer：订阅 + 本地缓存 ----------------
class Consumer {
public:
    Consumer(std::unique_ptr<IFactory> factory, const Kv_config& cfg)
        : _discovery(factory->CreateDiscovery(cfg)) {}

    void Start() {
        // WatchService 内部：先 ls 存量并回调 PUT，再建立 Watcher 推增量
        auto handle_res = _discovery->WatchService(
            "user-service",
            [this](const WatchEvent& ev) { OnEvent(ev); },
            /*replay_existing=*/true);

        if (!handle_res.ok()) {
            std::cerr << "[consumer] WatchService failed: "
                      << handle_res.message << "\n";
            return;
        }
        _handle = handle_res.value;
        std::cout << "[consumer] watching user-service\n";
    }

    void Stop() {
        if (_handle) _handle->Cancel();
    }

    // 供 main 打印当前缓存，验证发现结果
    void Dump() {
        std::lock_guard<std::mutex> lk(_mtx);
        std::cout << "[consumer] current instances (" << _cache.size() << "):\n";
        for (auto& [id, inst] : _cache) {
            std::cout << "  - " << id << " " << inst.ip << ":" << inst.port
                      << " version=" << inst.metadata["version"] << "\n";
        }
    }

private:
    void OnEvent(const WatchEvent& ev) {
        std::lock_guard<std::mutex> lk(_mtx);
        if (ev.type == EventType::PUT) {
            _cache[ev.instance.instance_id] = ev.instance;
            std::cout << "[consumer] JOIN  " << ev.instance.instance_id << "\n";
        } else {
            _cache.erase(ev.instance.instance_id);
            std::cout << "[consumer] LEAVE " << ev.instance.instance_id << "\n";
        }
    }

    std::unique_ptr<IDiscovery> _discovery;
    std::shared_ptr<IWatchHandler> _handle;
    std::map<std::string, ServiceInstance> _cache;
    std::mutex _mtx;
};

// ---------------- main：串起 Provider 和 Consumer ----------------
int main() {
    Kv_config cfg;
    cfg.endpoints   = "http://127.0.0.1:2379";
    cfg.base_path   = "/services";

    auto factory = CreateEtcdFactory();

    // Provider 在后台线程跑，30 秒后优雅下线
    std::thread provider_thread([&] {
        RunProvider(CreateEtcdFactory(), cfg);
    });

    // Consumer 在主线程订阅
    Consumer consumer(CreateEtcdFactory(), cfg);
    consumer.Start();

    // 观察 40 秒：前 30 秒能看到 inst-001 在线，
    // 30 秒后 Provider 下线，Consumer 应收到 LEAVE
    for (int i = 0; i < 400; ++i) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        consumer.Dump();
    }

    consumer.Stop();
    provider_thread.join();
    return 0;
}
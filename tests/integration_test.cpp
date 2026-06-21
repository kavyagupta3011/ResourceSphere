#include "UserManager.hpp"
#include "ResourceManager.hpp"
#include "RequestManager.hpp"
#include "BankersAlgorithm.hpp"
#include "Logger.hpp"
#include <iostream>
#include <thread>
#include <chrono>

int main() {
    Logger::instance().start("/tmp/rs_test.log");

    UserManager um;
    ResourceManager rm;
    RequestManager reqm(&um, &rm, 4);

    int alice = um.addUser("alice", UserType::STUDENT);
    int bob = um.addUser("bob", UserType::FACULTY);

    int gpu = rm.addResource("gpu-cluster", ResourceType::GPU, 2, 10);
    BankersAlgorithm::instance().registerResource(gpu, 2);

    long long r1 = reqm.submitRequest(alice, gpu, 1);
    long long r2 = reqm.submitRequest(bob, gpu, 1);
    long long r3 = reqm.submitRequest(alice, gpu, 1); // should wait, both instances taken

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    auto print = [&](long long id) {
        auto r = reqm.get(id);
        std::cout << "request " << id << " status=" << requestStatusToString(r->status) << "\n";
    };
    print(r1); print(r2); print(r3);

    std::cout << "wait queue size=" << reqm.waitQueue().size() << "\n";

    bool released = reqm.releaseRequest(r1);
    std::cout << "released r1=" << released << "\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    print(r3);

    auto [safe, seq] = BankersAlgorithm::instance().isSafe();
    std::cout << "safe=" << safe << " seq.size=" << seq.size() << "\n";

    Logger::instance().stop();
    return 0;
}

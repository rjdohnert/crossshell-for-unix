#include "inetd_server.hpp"

#include "inetd_logger.hpp"
#include "inetd_services.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <functional>
#include <list>
#include <mutex>
#include <system_error>
#include <thread>

namespace {

class ScopedSocket {
public:
    explicit ScopedSocket(SOCKET socket = INVALID_SOCKET) : socket_(socket) {}
    ~ScopedSocket() { Close(); }
    ScopedSocket(const ScopedSocket&) = delete;
    ScopedSocket& operator=(const ScopedSocket&) = delete;
    SOCKET Get() const { return socket_; }
    void Close() {
        if (socket_ != INVALID_SOCKET) {
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }
private:
    SOCKET socket_;
};

class ConnectionRegistry {
public:
    void Add(SOCKET socket) {
        std::lock_guard<std::mutex> lock(mutex_);
        sockets_.push_back(socket);
        if (stopping_) shutdown(socket, SD_BOTH);
    }

    void Remove(SOCKET socket) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = std::find(sockets_.begin(), sockets_.end(), socket);
        if (found != sockets_.end()) sockets_.erase(found);
    }

    void ShutdownAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        for (SOCKET socket : sockets_) shutdown(socket, SD_BOTH);
    }
private:
    std::mutex mutex_;
    std::vector<SOCKET> sockets_;
    bool stopping_ = false;
};

class ConnectionGuard {
public:
    ConnectionGuard(SOCKET socket, ConnectionRegistry& registry) : socket_(socket), registry_(registry) {
        registry_.Add(socket);
    }
    ~ConnectionGuard() {
        const SOCKET socket = socket_.Get();
        socket_.Close();
        registry_.Remove(socket);
    }
    SOCKET Get() const { return socket_.Get(); }
private:
    ScopedSocket socket_;
    ConnectionRegistry& registry_;
};

class WorkerPool {
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };
public:
    bool Start(std::function<void()> function) {
        Reap();
        workers_.emplace_back();
        Worker& worker = workers_.back();
        worker.finished = std::make_shared<std::atomic<bool>>(false);
        const auto finished = worker.finished;
        try {
            worker.thread = std::thread([finished, function = std::move(function)]() mutable {
                try {
                    function();
                } catch (const std::exception& exception) {
                    InetdLogger::Instance().Log(InetdLogLevel::Error,
                                                "service worker failed: " + std::string(exception.what()));
                }
                finished->store(true);
            });
        } catch (const std::system_error& exception) {
            workers_.pop_back();
            InetdLogger::Instance().Log(InetdLogLevel::Error,
                                        "cannot start service worker: " + std::string(exception.what()));
            return false;
        }
        return true;
    }

    void Reap() {
        for (auto worker = workers_.begin(); worker != workers_.end();) {
            if (worker->finished && worker->finished->load()) {
                if (worker->thread.joinable()) worker->thread.join();
                worker = workers_.erase(worker);
            } else {
                ++worker;
            }
        }
    }

    void JoinAll() {
        for (auto& worker : workers_) {
            if (worker.thread.joinable()) worker.thread.join();
        }
        workers_.clear();
    }

private:
    std::list<Worker> workers_;
};

struct BusyReset {
    std::shared_ptr<std::atomic<bool>> busy;
    ~BusyReset() { if (busy) busy->store(false); }
};

bool ResolveAddress(const InetdService& service, addrinfo*& result) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = service.socketType == "dgram" ? SOCK_DGRAM : SOCK_STREAM;
    hints.ai_protocol = service.protocol == "udp" ? IPPROTO_UDP : IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    if (!service.name.empty() &&
        std::all_of(service.name.begin(), service.name.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
        hints.ai_flags |= AI_NUMERICSERV;
    }
    return getaddrinfo(nullptr, service.name.c_str(), &hints, &result) == 0;
}

}

bool InetdServer::SetupSockets(std::vector<InetdService>& services) {
    if (services.size() > FD_SETSIZE) {
        InetdLogger::Instance().Log(InetdLogLevel::Error,
                                    "configuration has more listeners than Winsock select supports");
        return false;
    }
    size_t boundCount = 0;
    for (auto& service : services) {
        addrinfo* addresses = nullptr;
        if (!ResolveAddress(service, addresses) || !addresses) {
            InetdLogger::Instance().Log(InetdLogLevel::Error,
                                        "cannot resolve service port: " + service.name);
            continue;
        }

        SOCKET listener = INVALID_SOCKET;
        for (addrinfo* address = addresses; address; address = address->ai_next) {
            SOCKET candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
            if (candidate == INVALID_SOCKET) continue;

            BOOL exclusive = TRUE;
            if (setsockopt(candidate, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                           reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR) {
                closesocket(candidate);
                continue;
            }
            if (address->ai_family == AF_INET6) {
                DWORD dualStack = 0;
                setsockopt(candidate, IPPROTO_IPV6, IPV6_V6ONLY,
                           reinterpret_cast<const char*>(&dualStack), sizeof(dualStack));
            }
            if (bind(candidate, address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0) {
                listener = candidate;
                break;
            }
            closesocket(candidate);
        }
        freeaddrinfo(addresses);
        if (listener == INVALID_SOCKET) {
            InetdLogger::Instance().Log(InetdLogLevel::Error, "bind failed for '" + service.name +
                                        "' (Winsock error " + std::to_string(WSAGetLastError()) + ")");
            continue;
        }
        if (service.socketType == "stream" && listen(listener, SOMAXCONN) == SOCKET_ERROR) {
            InetdLogger::Instance().Log(InetdLogLevel::Error, "listen failed for '" + service.name +
                                        "' (Winsock error " + std::to_string(WSAGetLastError()) + ")");
            closesocket(listener);
            continue;
        }
        service.listenSocket = listener;
        ++boundCount;
        InetdLogger::Instance().Log(InetdLogLevel::Info,
                                    "listening on service '" + service.name + "'");
    }
    return boundCount != 0;
}

int InetdServer::Run(std::vector<InetdService>& services, std::atomic<bool>& running) {
    WorkerPool workers;
    ConnectionRegistry connections;

    while (running.load()) {
        fd_set readSet;
        FD_ZERO(&readSet);
        size_t activeListeners = 0;
        for (const auto& service : services) {
            if (service.listenSocket != INVALID_SOCKET &&
                (!service.busy || !service.busy->load())) {
                FD_SET(service.listenSocket, &readSet);
                ++activeListeners;
            }
        }
        if (activeListeners == 0) {
            const bool anyListener = std::any_of(services.begin(), services.end(), [](const InetdService& service) {
                return service.listenSocket != INVALID_SOCKET;
            });
            if (!anyListener) {
                InetdLogger::Instance().Log(InetdLogLevel::Error, "no listening sockets are available");
                break;
            }
            workers.Reap();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        timeval timeout{};
        timeout.tv_sec = 1;
        const int ready = select(0, &readSet, nullptr, nullptr, &timeout);
        if (ready == SOCKET_ERROR) {
            if (running.load()) {
                InetdLogger::Instance().Log(InetdLogLevel::Error, "select failed (Winsock error " +
                                            std::to_string(WSAGetLastError()) + ")");
            }
            continue;
        }
        if (ready == 0) {
            workers.Reap();
            continue;
        }

        for (auto& service : services) {
            if (service.listenSocket == INVALID_SOCKET || !FD_ISSET(service.listenSocket, &readSet)) continue;
            if (service.socketType == "dgram") {
                InetdServices::HandleUdp(service.listenSocket, service.handler);
                continue;
            }

            sockaddr_storage address{};
            int addressLength = sizeof(address);
            const SOCKET client = accept(service.listenSocket, reinterpret_cast<sockaddr*>(&address), &addressLength);
            if (client == INVALID_SOCKET) {
                if (running.load()) {
                    InetdLogger::Instance().Log(InetdLogLevel::Warning, "accept failed for '" + service.name +
                                                "' (Winsock error " + std::to_string(WSAGetLastError()) + ")");
                }
                continue;
            }

            const bool waitService = service.waitMode == "wait";
            if (waitService) service.busy->store(true);
            const auto busy = waitService ? service.busy : std::shared_ptr<std::atomic<bool>>{};
            const bool started = workers.Start([client, service, busy, &connections]() {
                ConnectionGuard connection(client, connections);
                BusyReset reset{busy};
                if (service.program == "internal") {
                    InetdServices::HandleTcp(connection.Get(), service);
                } else {
                    InetdServices::LaunchTcp(connection.Get(), service);
                }
            });
            if (!started) {
                closesocket(client);
                if (waitService) service.busy->store(false);
            }
        }
    }

    for (auto& service : services) {
        if (service.listenSocket != INVALID_SOCKET) {
            closesocket(service.listenSocket);
            service.listenSocket = INVALID_SOCKET;
        }
    }
    connections.ShutdownAll();
    workers.JoinAll();
    return 0;
}

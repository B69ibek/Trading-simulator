#include "order_book.hpp"
#include "order_factory.hpp"
#include "trader.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

using namespace sim;

struct Options {
    int traders = 8;
    int orders = 50000;           // per trader
    std::uint64_t seed = 42;
    double market = 0.15, ioc = 0.05, cancel = 0.10;
    bool monitor = true;
};

static void usage(const char* prog) {
    std::cout << "Usage: " << prog << " [options]\n"
              << "  --traders N        concurrent trader threads (default 8)\n"
              << "  --orders N         actions per trader (default 50000)\n"
              << "  --seed N           RNG seed (default 42)\n"
              << "  --market-ratio R   fraction of market orders (default 0.15)\n"
              << "  --ioc-ratio R      fraction of IOC orders (default 0.05)\n"
              << "  --cancel-ratio R   fraction of cancel actions (default 0.10)\n"
              << "  --no-monitor       disable live status output\n";
}

static bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* v = nullptr;
        if (a == "--help" || a == "-h") return false;
        else if (a == "--no-monitor") o.monitor = false;
        else if (a == "--traders" && (v = next())) o.traders = std::atoi(v);
        else if (a == "--orders" && (v = next())) o.orders = std::atoi(v);
        else if (a == "--seed" && (v = next())) o.seed = std::strtoull(v, nullptr, 10);
        else if (a == "--market-ratio" && (v = next())) o.market = std::atof(v);
        else if (a == "--ioc-ratio" && (v = next())) o.ioc = std::atof(v);
        else if (a == "--cancel-ratio" && (v = next())) o.cancel = std::atof(v);
        else { std::cerr << "Unknown/incomplete option: " << a << "\n"; return false; }
    }
    return o.traders > 0 && o.orders > 0;
}

int main(int argc, char** argv) {
    Options opt;
    if (!parse(argc, argv, opt)) { usage(argv[0]); return 2; }

    OrderBook book;                  // price-time priority by default
    OrderFactory factory;

    // Seed some resting liquidity around the fair value.
    for (int i = 1; i <= 5; ++i) {
        book.submit(factory.create({OrderType::Limit, Side::Buy,  50, 10000 - i, "seed"}));
        book.submit(factory.create({OrderType::Limit, Side::Sell, 50, 10000 + i, "seed"}));
    }

    std::vector<Trader> traders;
    traders.reserve(opt.traders);
    for (int t = 0; t < opt.traders; ++t) {
        TraderConfig cfg;
        cfg.name = "T" + std::to_string(t);
        cfg.orders = opt.orders;
        cfg.marketRatio = opt.market;
        cfg.iocRatio = opt.ioc;
        cfg.cancelRatio = opt.cancel;
        cfg.seed = opt.seed + 7919ULL * (t + 1);
        traders.emplace_back(cfg, book, factory);
    }

    std::cout << "Trading simulator | strategy=" << book.strategyName()
              << " | traders=" << opt.traders << " | actions/trader=" << opt.orders << "\n";

    std::atomic<bool> running{true};
    const auto start = std::chrono::steady_clock::now();
    std::thread monitor;
    if (opt.monitor) {
        monitor = std::thread([&] {
            while (running.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                const auto s = book.snapshot();
                const auto st = book.stats();
                const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                std::cout << std::fixed << std::setprecision(2) << "[t=" << t << "s] orders=" << st.ordersSubmitted
                          << " trades=" << st.trades << " bid="
                          << (s.bestBid ? std::to_string(*s.bestBid) : "-") << " ask="
                          << (s.bestAsk ? std::to_string(*s.bestAsk) : "-") << "\n";
            }
        });
    }

    std::vector<std::thread> threads;
    for (auto& tr : traders) threads.emplace_back([&tr] { tr.run(); });
    for (auto& th : threads) th.join();

    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    running = false;
    if (monitor.joinable()) monitor.join();

    const auto st = book.stats();
    const auto snap = book.snapshot();
    std::uint64_t placed = 0, cancels = 0;
    for (const auto& t : traders) { placed += t.placed(); cancels += t.cancels(); }

    std::cout << "\n=== Summary ===\n"
              << std::fixed << std::setprecision(3)
              << "elapsed            : " << secs << " s\n"
              << std::setprecision(0)
              << "throughput         : " << (st.ordersSubmitted / secs) << " orders/s\n"
              << "orders submitted   : " << st.ordersSubmitted << " (traders placed " << placed << ")\n"
              << "cancel requests    : " << cancels << " (successful " << st.ordersCancelled << ")\n"
              << "trades             : " << st.trades << "\n"
              << "traded volume      : " << st.tradedQty << "\n"
              << "resting orders     : " << snap.bidOrders << " bids / " << snap.askOrders << " asks\n"
              << "best bid / ask     : " << (snap.bestBid ? std::to_string(*snap.bestBid) : "-") << " / "
              << (snap.bestAsk ? std::to_string(*snap.bestAsk) : "-") << "\n";

    if (auto err = book.verify()) {
        std::cout << "INTEGRITY CHECK    : FAILED - " << *err << "\n";
        return 1;
    }
    std::cout << "INTEGRITY CHECK    : PASSED (book uncrossed, quantity conserved)\n";
    return 0;
}

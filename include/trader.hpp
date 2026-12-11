#pragma once
#include "order_book.hpp"
#include "order_factory.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>

namespace sim {

struct TraderConfig {
    std::string name;
    int         orders = 10000;      // actions to perform (order or cancel)
    double      marketRatio = 0.15;
    double      iocRatio = 0.05;
    double      cancelRatio = 0.10;
    Price       fairValue = 10000;   // used when the book is empty
    double      priceSigma = 6.0;    // price noise in ticks
    Quantity    maxQty = 100;
    std::uint64_t seed = 1;
};

// One simulated participant; run() is the body of its thread. Each trader has
// its own RNG and counters (no shared mutable state except the OrderBook).
class Trader {
public:
    Trader(TraderConfig cfg, OrderBook& book, OrderFactory& factory)
        : cfg_(std::move(cfg)), book_(book), factory_(factory) {}

    void run() {
        std::mt19937_64 rng(cfg_.seed);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        std::uniform_int_distribution<Quantity> qty(1, cfg_.maxQty);
        std::normal_distribution<double> noise(0.0, cfg_.priceSigma);
        std::vector<OrderId> live;   // my orders that were resting when last seen

        for (int i = 0; i < cfg_.orders; ++i) {
            if (!live.empty() && unit(rng) < cfg_.cancelRatio) {
                const std::size_t idx = rng() % live.size();
                book_.cancel(live[idx]);          // may fail if it filled meanwhile
                live[idx] = live.back();
                live.pop_back();
                ++cancels_;
                continue;
            }

            OrderRequest req;
            req.side = unit(rng) < 0.5 ? Side::Buy : Side::Sell;
            req.quantity = qty(rng);
            req.trader = cfg_.name;

            const double kind = unit(rng);
            if (kind < cfg_.marketRatio) {
                req.type = OrderType::Market;
            } else {
                req.type = kind < cfg_.marketRatio + cfg_.iocRatio ? OrderType::ImmediateOrCancel
                                                                   : OrderType::Limit;
                const BookSnapshot s = book_.topOfBook();
                Price ref = cfg_.fairValue;
                if (s.bestBid && s.bestAsk) ref = (*s.bestBid + *s.bestAsk) / 2;
                else if (s.bestBid)         ref = *s.bestBid;
                else if (s.bestAsk)         ref = *s.bestAsk;
                const Price skew = req.side == Side::Buy ? -1 : 1;
                req.price = std::max<Price>(1, ref + skew + std::llround(noise(rng)));
            }

            const SubmitResult r = book_.submit(factory_.create(req));
            ++placed_;
            if (r.resting > 0) live.push_back(r.orderId);
        }
    }

    std::uint64_t placed() const { return placed_; }
    std::uint64_t cancels() const { return cancels_; }
    const std::string& name() const { return cfg_.name; }

private:
    TraderConfig cfg_;
    OrderBook& book_;
    OrderFactory& factory_;
    std::uint64_t placed_ = 0, cancels_ = 0;
};

}  // namespace sim

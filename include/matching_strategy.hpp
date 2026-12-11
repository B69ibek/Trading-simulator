#pragma once
#include "book_side.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace sim {

struct Fill {
    OrderId  restingOrderId;
    Price    price;
    Quantity quantity;
};

// Strategy interface: how an incoming order is matched against the opposite
// side. The OrderBook owns one and is agnostic to the algorithm.
class MatchingStrategy {
public:
    virtual ~MatchingStrategy() = default;
    virtual std::string name() const = 0;
    virtual void match(Order& incoming, BookSide& opposite, std::vector<Fill>& fills) = 0;
};

// Price-time priority (FIFO): best price first; within a price, earliest
// arrival first. Trades execute at the resting order's price.
class PriceTimePriorityStrategy final : public MatchingStrategy {
public:
    std::string name() const override { return "price-time-priority"; }

    void match(Order& incoming, BookSide& opposite, std::vector<Fill>& fills) override {
        while (incoming.remaining() > 0 && !opposite.empty()) {
            const Price levelPrice = opposite.bestPrice();
            if (!incoming.crosses(levelPrice)) break;        // best price no longer acceptable

            Order& resting = *opposite.bestLevel().front();  // oldest at best price
            const Quantity qty = std::min(incoming.remaining(), resting.remaining());
            incoming.fill(qty);
            resting.fill(qty);
            fills.push_back({resting.id(), levelPrice, qty});

            if (resting.remaining() == 0) opposite.popBestFront();
        }
    }
};

}  // namespace sim

#pragma once
#include "matching_strategy.hpp"
#include "order.hpp"
#include "types.hpp"

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace sim {

struct SubmitResult {
    OrderId     orderId = 0;
    Quantity    filled = 0;
    Quantity    resting = 0;     // quantity now sitting on the book
    Quantity    discarded = 0;   // unfilled remainder of market/IOC orders
    std::size_t tradeCount = 0;
};

struct BookSnapshot {
    std::optional<Price> bestBid, bestAsk;
    Quantity    bidDepth = 0, askDepth = 0;
    std::size_t bidOrders = 0, askOrders = 0;
};

struct BookStats {
    std::uint64_t ordersSubmitted = 0, ordersCancelled = 0, trades = 0;
    Quantity submittedQty = 0, tradedQty = 0, cancelledQty = 0, discardedQty = 0;
};

// Thread-safe limit order book. A single mutex guards all state; every public
// method takes it, so each submit/cancel (including the whole matching loop)
// is atomic with respect to every other thread.
class OrderBook {
public:
    explicit OrderBook(std::unique_ptr<MatchingStrategy> strategy =
                           std::make_unique<PriceTimePriorityStrategy>());

    SubmitResult submit(OrderPtr order);
    bool cancel(OrderId id);                 // false if already filled/unknown

    BookSnapshot snapshot() const;           // full snapshot incl. depth: O(resting orders)
    BookSnapshot topOfBook() const;          // best bid/ask only: O(1), for hot paths
    BookStats stats() const;
    std::vector<Trade> trades() const;       // copy of the trade log
    std::string strategyName() const;

    // Checks invariants; returns an error message or nullopt when consistent:
    //  - book not crossed, trade ids/prices/quantities sane
    //  - quantity conservation: submitted == 2*traded + resting + cancelled + discarded
    std::optional<std::string> verify() const;

private:
    mutable std::mutex mutex_;
    std::unique_ptr<MatchingStrategy> strategy_;
    BookSide bids_{Side::Buy};
    BookSide asks_{Side::Sell};
    std::vector<Trade> trades_;
    BookStats stats_;
    Sequence nextSequence_ = 0;
    TradeId  nextTradeId_ = 0;
};

}  // namespace sim

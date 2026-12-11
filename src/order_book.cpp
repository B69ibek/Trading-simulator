#include "order_book.hpp"

#include <sstream>
#include <stdexcept>

namespace sim {

OrderBook::OrderBook(std::unique_ptr<MatchingStrategy> strategy) : strategy_(std::move(strategy)) {
    if (!strategy_) throw std::invalid_argument("matching strategy required");
}

SubmitResult OrderBook::submit(OrderPtr order) {
    if (!order) throw std::invalid_argument("null order");
    std::lock_guard<std::mutex> lock(mutex_);

    order->sequence_ = ++nextSequence_;   // arrival order == time priority
    const Quantity startQty = order->remaining();
    ++stats_.ordersSubmitted;
    stats_.submittedQty += startQty;

    const bool isBuy = order->side() == Side::Buy;
    BookSide& opposite = isBuy ? asks_ : bids_;
    BookSide& own      = isBuy ? bids_ : asks_;

    std::vector<Fill> fills;
    strategy_->match(*order, opposite, fills);

    for (const Fill& f : fills) {
        trades_.push_back(Trade{++nextTradeId_,
                                isBuy ? order->id() : f.restingOrderId,
                                isBuy ? f.restingOrderId : order->id(),
                                f.price, f.quantity, order->sequence()});
        stats_.tradedQty += f.quantity;
        ++stats_.trades;
    }

    SubmitResult res;
    res.orderId = order->id();
    res.filled = startQty - order->remaining();
    res.tradeCount = fills.size();

    if (order->remaining() > 0) {
        if (order->restsOnBook()) {
            own.add(order);
            res.resting = order->remaining();
        } else {
            res.discarded = order->remaining();
            stats_.discardedQty += res.discarded;
        }
    }
    return res;
}

bool OrderBook::cancel(OrderId id) {
    std::lock_guard<std::mutex> lock(mutex_);
    OrderPtr order = bids_.remove(id);
    if (!order) order = asks_.remove(id);
    if (!order) return false;
    ++stats_.ordersCancelled;
    stats_.cancelledQty += order->remaining();
    return true;
}

BookSnapshot OrderBook::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    BookSnapshot s;
    if (!bids_.empty()) s.bestBid = bids_.bestPrice();
    if (!asks_.empty()) s.bestAsk = asks_.bestPrice();
    s.bidDepth = bids_.depth();
    s.askDepth = asks_.depth();
    s.bidOrders = bids_.orderCount();
    s.askOrders = asks_.orderCount();
    return s;
}

BookSnapshot OrderBook::topOfBook() const {
    std::lock_guard<std::mutex> lock(mutex_);
    BookSnapshot s;
    if (!bids_.empty()) s.bestBid = bids_.bestPrice();
    if (!asks_.empty()) s.bestAsk = asks_.bestPrice();
    return s;
}

BookStats OrderBook::stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stats_;
}

std::vector<Trade> OrderBook::trades() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return trades_;
}

std::string OrderBook::strategyName() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return strategy_->name();
}

std::optional<std::string> OrderBook::verify() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::ostringstream err;

    if (!bids_.empty() && !asks_.empty() && bids_.bestPrice() >= asks_.bestPrice()) {
        err << "crossed book: bid " << bids_.bestPrice() << " >= ask " << asks_.bestPrice();
        return err.str();
    }
    TradeId prev = 0;
    for (const Trade& t : trades_) {
        if (t.id != prev + 1 || t.price <= 0 || t.quantity <= 0 || t.buyOrderId == t.sellOrderId) {
            err << "bad trade #" << t.id;
            return err.str();
        }
        prev = t.id;
    }
    const Quantity resting = bids_.depth() + asks_.depth();
    const Quantity accounted = 2 * stats_.tradedQty + resting + stats_.cancelledQty + stats_.discardedQty;
    if (accounted != stats_.submittedQty) {
        err << "quantity mismatch: submitted=" << stats_.submittedQty << " accounted=" << accounted;
        return err.str();
    }
    return std::nullopt;
}

}  // namespace sim

#pragma once
#include "order.hpp"

#include <atomic>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace sim {

struct OrderRequest {
    OrderType type = OrderType::Limit;
    Side side = Side::Buy;
    Quantity quantity = 0;
    Price price = 0;          // ignored for market orders
    std::string trader;
};

// Factory with a registry of creators. Adding an order type = registering one
// lambda; no existing code changes. IDs come from an atomic counter so
// create() is safe to call from many threads. Call registerType() only
// during setup (before worker threads start).
class OrderFactory {
public:
    using Creator = std::function<OrderPtr(OrderId, const OrderRequest&)>;

    OrderFactory() {
        registerType(OrderType::Market, [](OrderId id, const OrderRequest& r) -> OrderPtr {
            return std::make_shared<MarketOrder>(id, r.side, r.quantity, r.trader);
        });
        registerType(OrderType::Limit, [](OrderId id, const OrderRequest& r) -> OrderPtr {
            return std::make_shared<LimitOrder>(id, r.side, r.quantity, r.trader, r.price);
        });
        registerType(OrderType::ImmediateOrCancel, [](OrderId id, const OrderRequest& r) -> OrderPtr {
            return std::make_shared<ImmediateOrCancelOrder>(id, r.side, r.quantity, r.trader, r.price);
        });
    }

    void registerType(OrderType type, Creator creator) { creators_[type] = std::move(creator); }

    OrderPtr create(const OrderRequest& req) {
        if (req.quantity <= 0) throw std::invalid_argument("quantity must be positive");
        if (req.type != OrderType::Market && req.price <= 0)
            throw std::invalid_argument("limit price must be positive");
        auto it = creators_.find(req.type);
        if (it == creators_.end()) throw std::invalid_argument("unregistered order type");
        return it->second(nextId_.fetch_add(1, std::memory_order_relaxed), req);
    }

private:
    std::unordered_map<OrderType, Creator> creators_;
    std::atomic<OrderId> nextId_{1};
};

}  // namespace sim

#pragma once
#include <cstdint>

namespace sim {

using OrderId  = std::uint64_t;
using TradeId  = std::uint64_t;
using Sequence = std::uint64_t;   // arrival order assigned by the book (defines time priority)
using Price    = std::int64_t;    // integer ticks: avoids floating-point comparison bugs
using Quantity = std::int64_t;

enum class Side { Buy, Sell };
enum class OrderType { Market, Limit, ImmediateOrCancel };

inline const char* toString(Side s) { return s == Side::Buy ? "BUY" : "SELL"; }
inline const char* toString(OrderType t) {
    switch (t) {
        case OrderType::Market:            return "MARKET";
        case OrderType::Limit:             return "LIMIT";
        case OrderType::ImmediateOrCancel: return "IOC";
    }
    return "?";
}

struct Trade {
    TradeId  id;
    OrderId  buyOrderId;
    OrderId  sellOrderId;
    Price    price;          // always the resting (maker) order's price
    Quantity quantity;
    Sequence takerSequence;  // arrival sequence of the aggressing order
};

}  // namespace sim

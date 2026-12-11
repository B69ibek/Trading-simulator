#pragma once
#include "types.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace sim {

class OrderBook;

// Abstract order. Concrete types decide (a) whether they can trade at a given
// resting price and (b) whether an unfilled remainder rests on the book.
// The matching engine only talks to this interface (polymorphism), so new
// order types need no changes to the engine.
//
// Thread-safety: an Order is owned by one thread until submitted; afterwards
// it is mutated only while the OrderBook's mutex is held.
class Order {
public:
    Order(OrderId id, Side side, Quantity qty, std::string trader)
        : id_(id), side_(side), initial_(qty), remaining_(qty),
          trader_(std::move(trader)), created_(std::chrono::steady_clock::now()) {}
    virtual ~Order() = default;

    virtual OrderType type() const = 0;
    // Can this order trade against a resting order priced at `restingPrice`?
    virtual bool crosses(Price restingPrice) const = 0;
    // Does an unfilled remainder stay on the book?
    virtual bool restsOnBook() const = 0;
    virtual std::optional<Price> limitPrice() const { return std::nullopt; }

    OrderId id() const { return id_; }
    Side side() const { return side_; }
    Quantity initialQuantity() const { return initial_; }
    Quantity remaining() const { return remaining_; }
    Sequence sequence() const { return sequence_; }
    const std::string& trader() const { return trader_; }
    std::chrono::steady_clock::time_point createdAt() const { return created_; }

    void fill(Quantity q) {
        if (q <= 0 || q > remaining_) throw std::logic_error("invalid fill quantity");
        remaining_ -= q;
    }

private:
    friend class OrderBook;  // only the book assigns the arrival sequence
    OrderId id_;
    Side side_;
    Quantity initial_;
    Quantity remaining_;
    std::string trader_;
    Sequence sequence_ = 0;
    std::chrono::steady_clock::time_point created_;
};

using OrderPtr = std::shared_ptr<Order>;

// Executes immediately at the best available prices; never rests.
class MarketOrder : public Order {
public:
    using Order::Order;
    OrderType type() const override { return OrderType::Market; }
    bool crosses(Price) const override { return true; }
    bool restsOnBook() const override { return false; }
};

// Executes at its limit price or better; remainder rests on the book.
class LimitOrder : public Order {
public:
    LimitOrder(OrderId id, Side side, Quantity qty, std::string trader, Price price)
        : Order(id, side, qty, std::move(trader)), price_(price) {}
    OrderType type() const override { return OrderType::Limit; }
    bool crosses(Price restingPrice) const override {
        return side() == Side::Buy ? restingPrice <= price_ : restingPrice >= price_;
    }
    bool restsOnBook() const override { return true; }
    std::optional<Price> limitPrice() const override { return price_; }
private:
    Price price_;
};

// Limit-priced, but whatever cannot fill immediately is cancelled.
class ImmediateOrCancelOrder final : public LimitOrder {
public:
    using LimitOrder::LimitOrder;
    OrderType type() const override { return OrderType::ImmediateOrCancel; }
    bool restsOnBook() const override { return false; }
};

}  // namespace sim

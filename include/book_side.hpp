#pragma once
#include "order.hpp"

#include <algorithm>
#include <deque>
#include <iterator>
#include <map>
#include <unordered_map>

namespace sim {

// One side of the book: price levels (ordered map) each holding a FIFO queue.
// Best bid = highest price, best ask = lowest. Not thread-safe by itself; the
// OrderBook serialises all access with its mutex.
class BookSide {
public:
    using Level = std::deque<OrderPtr>;

    explicit BookSide(Side side) : side_(side) {}

    bool empty() const { return levels_.empty(); }
    std::size_t orderCount() const { return index_.size(); }

    Price bestPrice() const {
        return side_ == Side::Buy ? levels_.rbegin()->first : levels_.begin()->first;
    }
    Level& bestLevel() {
        return side_ == Side::Buy ? levels_.rbegin()->second : levels_.begin()->second;
    }

    void add(const OrderPtr& order) {
        levels_[*order->limitPrice()].push_back(order);   // push_back == time priority
        index_[order->id()] = order;
    }

    // Removes the front order of the best level (after it is fully filled).
    void popBestFront() {
        auto it = bestIter();
        index_.erase(it->second.front()->id());
        it->second.pop_front();
        if (it->second.empty()) levels_.erase(it);
    }

    // Cancels by id. Returns the order, or nullptr if not resting here.
    OrderPtr remove(OrderId id) {
        auto found = index_.find(id);
        if (found == index_.end()) return nullptr;
        OrderPtr order = found->second;
        index_.erase(found);
        auto lvl = levels_.find(*order->limitPrice());
        auto& q = lvl->second;
        q.erase(std::find_if(q.begin(), q.end(), [id](const OrderPtr& o) { return o->id() == id; }));
        if (q.empty()) levels_.erase(lvl);
        return order;
    }

    Quantity depth() const {
        Quantity total = 0;
        for (const auto& [price, q] : levels_)
            for (const auto& o : q) total += o->remaining();
        return total;
    }

private:
    std::map<Price, Level>::iterator bestIter() {
        return side_ == Side::Buy ? std::prev(levels_.end()) : levels_.begin();
    }

    Side side_;
    std::map<Price, Level> levels_;
    std::unordered_map<OrderId, OrderPtr> index_;
};

}  // namespace sim

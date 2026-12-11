# Multithreaded Trading Simulator (C++17)

A limit-order-book trading simulator where concurrent trader threads submit
market, limit and IOC orders to a thread-safe order book that matches with
strict **price-time priority**.

## Build & run

```bash
make              # builds build/trading_sim and build/test_order_book
make test         # unit + concurrency tests
make run          # default simulation: 8 traders x 50,000 actions
make tsan         # tests under ThreadSanitizer

./build/trading_sim --traders 16 --orders 100000 --seed 7 --cancel-ratio 0.15
```
(A `CMakeLists.txt` is included too; `-DSANITIZE=thread` enables TSan.)

## Architecture

| Component | File | Pattern / role |
|---|---|---|
| `Order` → `MarketOrder`, `LimitOrder` → `ImmediateOrCancelOrder` | `order.hpp` | **Inheritance + polymorphism.** The engine uses only `crosses(price)` and `restsOnBook()`, so new order types need no engine changes. |
| `OrderFactory` | `order_factory.hpp` | **Factory** with a creator registry; validates input; atomic ID generation (thread-safe). |
| `MatchingStrategy` → `PriceTimePriorityStrategy` | `matching_strategy.hpp` | **Strategy.** The book is injected with an algorithm; e.g. add a pro-rata one without touching the book. |
| `BookSide` | `book_side.hpp` | `std::map<Price, deque<Order>>` (price priority across levels, FIFO within a level) + id index for cancels. |
| `OrderBook` | `order_book.hpp/.cpp` | One `std::mutex` makes every `submit`/`cancel` (whole matching loop) atomic. Assigns arrival sequence under the lock. |
| `Trader` | `trader.hpp` | One thread each, own RNG; mixes market/limit/IOC/cancel around the mid price. |

### Matching rules
1. Better price first (highest bid / lowest ask).
2. Same price: earliest arrival (sequence assigned inside the lock) first.
3. Trades execute at the **resting** order's price.
4. Limit remainder rests; market/IOC remainder is discarded.

### Why it's correct under concurrency
* All book state is touched only while holding `mutex_`; time priority comes
  from a sequence number assigned under that lock, not from wall-clock time.
* `OrderBook::verify()` checks after the run that the book is not crossed,
  trade ids are gapless, and **quantity is conserved**:
  `submitted == 2*traded + resting + cancelled + discarded`.
  Any lost/duplicated update from a race would break this equation.
* Tests include an 8-thread stress test; the suite also runs clean under TSan.

## Design notes / possible extensions
* Prices are integer ticks (no floating-point comparisons).
* Single coarse lock = simple and provably correct. To scale further: shard by
  instrument (one book per symbol) or move to a single-writer matching thread
  fed by a lock-free queue.
* `snapshot()` is O(resting orders); hot paths use O(1) `topOfBook()`.
* Cancel is O(level size). Self-trade prevention is not implemented.
* Ideas: stop orders, FOK, pro-rata strategy, multi-symbol engine, latency histograms.

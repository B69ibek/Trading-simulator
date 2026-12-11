#include "order_book.hpp"
#include "order_factory.hpp"
#include "trader.hpp"

#include <iostream>
#include <thread>
#include <vector>

using namespace sim;

static int failures = 0;
#define CHECK(cond)                                                                    \
    do { if (!(cond)) { ++failures; std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__ \
                                              << "  " #cond "\n"; } } while (0)

static OrderPtr make(OrderFactory& f, OrderType t, Side s, Quantity q, Price p = 0) {
    return f.create({t, s, q, p, "test"});
}

static void testPriceThenTimePriority() {
    OrderBook book; OrderFactory f;
    auto a = make(f, OrderType::Limit, Side::Sell, 100, 101);
    auto b = make(f, OrderType::Limit, Side::Sell, 50, 100);
    auto c = make(f, OrderType::Limit, Side::Sell, 50, 100);
    book.submit(a); book.submit(b); book.submit(c);
    auto r = book.submit(make(f, OrderType::Limit, Side::Buy, 120, 101));
    auto t = book.trades();
    CHECK(r.filled == 120 && r.tradeCount == 3 && r.resting == 0);
    CHECK(t.size() == 3);
    CHECK(t[0].sellOrderId == b->id() && t[0].price == 100 && t[0].quantity == 50);  // best price, oldest
    CHECK(t[1].sellOrderId == c->id() && t[1].price == 100 && t[1].quantity == 50);  // same price, later
    CHECK(t[2].sellOrderId == a->id() && t[2].price == 101 && t[2].quantity == 20);  // next price
    CHECK(book.snapshot().askDepth == 80);
    CHECK(!book.verify());
}

static void testSellSideMatching() {
    OrderBook book; OrderFactory f;
    auto a = make(f, OrderType::Limit, Side::Buy, 10, 100);
    book.submit(make(f, OrderType::Limit, Side::Buy, 10, 99));
    book.submit(a);
    book.submit(make(f, OrderType::Limit, Side::Sell, 15, 99));
    auto t = book.trades();
    CHECK(t.size() == 2);
    CHECK(t[0].buyOrderId == a->id() && t[0].price == 100 && t[0].quantity == 10);
    CHECK(t[1].price == 99 && t[1].quantity == 5);
    CHECK(!book.verify());
}

static void testTradeAtRestingPrice() {
    OrderBook book; OrderFactory f;
    book.submit(make(f, OrderType::Limit, Side::Sell, 10, 100));
    book.submit(make(f, OrderType::Limit, Side::Buy, 10, 105));
    CHECK(book.trades().size() == 1 && book.trades()[0].price == 100);
}

static void testNonCrossingRests() {
    OrderBook book; OrderFactory f;
    book.submit(make(f, OrderType::Limit, Side::Sell, 10, 100));
    auto r = book.submit(make(f, OrderType::Limit, Side::Buy, 10, 99));
    auto s = book.snapshot();
    CHECK(r.filled == 0 && r.resting == 10);
    CHECK(s.bestBid == 99 && s.bestAsk == 100 && book.trades().empty());
}

static void testPartialFillRests() {
    OrderBook book; OrderFactory f;
    book.submit(make(f, OrderType::Limit, Side::Sell, 40, 100));
    auto r = book.submit(make(f, OrderType::Limit, Side::Buy, 100, 100));
    auto s = book.snapshot();
    CHECK(r.filled == 40 && r.resting == 60);
    CHECK(!s.bestAsk && s.bestBid == 100 && s.bidDepth == 60);
}

static void testMarketOrderSweepsAndDiscards() {
    OrderBook book; OrderFactory f;
    book.submit(make(f, OrderType::Limit, Side::Sell, 30, 100));
    book.submit(make(f, OrderType::Limit, Side::Sell, 30, 101));
    auto r = book.submit(make(f, OrderType::Market, Side::Buy, 100));
    CHECK(r.filled == 60 && r.discarded == 40 && r.resting == 0 && r.tradeCount == 2);
    auto s = book.snapshot();
    CHECK(!s.bestBid && !s.bestAsk);
    CHECK(!book.verify());
}

static void testIOC() {
    OrderBook book; OrderFactory f;
    book.submit(make(f, OrderType::Limit, Side::Sell, 10, 100));
    auto r = book.submit(make(f, OrderType::ImmediateOrCancel, Side::Buy, 25, 100));
    CHECK(r.filled == 10 && r.discarded == 15 && r.resting == 0);
    CHECK(!book.snapshot().bestBid);
    // IOC priced below the ask does nothing and does not rest
    book.submit(make(f, OrderType::Limit, Side::Sell, 10, 100));
    auto r2 = book.submit(make(f, OrderType::ImmediateOrCancel, Side::Buy, 5, 99));
    CHECK(r2.filled == 0 && r2.discarded == 5 && !book.snapshot().bestBid);
    CHECK(!book.verify());
}

static void testCancel() {
    OrderBook book; OrderFactory f;
    auto o = make(f, OrderType::Limit, Side::Buy, 10, 100);
    book.submit(o);
    CHECK(book.cancel(o->id()));
    CHECK(!book.cancel(o->id()));
    CHECK(!book.snapshot().bestBid);

    auto s = make(f, OrderType::Limit, Side::Sell, 10, 100);
    book.submit(s);
    book.submit(make(f, OrderType::Market, Side::Buy, 10));
    CHECK(!book.cancel(s->id()));  // already filled
    CHECK(!book.verify());
}

static void testFactoryValidation() {
    OrderFactory f;
    bool t1 = false, t2 = false;
    try { f.create({OrderType::Limit, Side::Buy, 0, 100, "x"}); } catch (const std::invalid_argument&) { t1 = true; }
    try { f.create({OrderType::Limit, Side::Buy, 10, 0, "x"}); } catch (const std::invalid_argument&) { t2 = true; }
    CHECK(t1 && t2);
    CHECK(f.create({OrderType::Market, Side::Buy, 5, 0, "x"})->type() == OrderType::Market);
    CHECK(f.create({OrderType::ImmediateOrCancel, Side::Sell, 5, 9, "x"})->type() == OrderType::ImmediateOrCancel);
}

static void testConcurrentStress() {
    OrderBook book; OrderFactory f;
    const int kThreads = 8;
    std::vector<Trader> traders;
    traders.reserve(kThreads);
    for (int i = 0; i < kThreads; ++i) {
        TraderConfig c; c.name = "S" + std::to_string(i); c.orders = 20000; c.seed = 100 + i;
        traders.emplace_back(c, book, f);
    }
    std::vector<std::thread> ts;
    for (auto& t : traders) ts.emplace_back([&t] { t.run(); });
    for (auto& t : ts) t.join();

    auto err = book.verify();
    if (err) std::cerr << "  verify: " << *err << "\n";
    CHECK(!err);
    std::uint64_t placed = 0;
    for (auto& t : traders) placed += t.placed();
    CHECK(book.stats().ordersSubmitted == placed);   // no lost updates
    CHECK(book.stats().trades > 0);
}

int main() {
    struct { const char* name; void (*fn)(); } tests[] = {
        {"price-then-time priority", testPriceThenTimePriority},
        {"sell-side matching", testSellSideMatching},
        {"trade at resting price", testTradeAtRestingPrice},
        {"non-crossing order rests", testNonCrossingRests},
        {"partial fill rests remainder", testPartialFillRests},
        {"market order sweep + discard", testMarketOrderSweepsAndDiscards},
        {"IOC semantics", testIOC},
        {"cancel", testCancel},
        {"factory validation", testFactoryValidation},
        {"concurrent stress (8 threads)", testConcurrentStress},
    };
    for (auto& t : tests) {
        const int before = failures;
        t.fn();
        std::cout << (failures == before ? "[ OK ] " : "[FAIL] ") << t.name << "\n";
    }
    std::cout << (failures ? "\nFAILED\n" : "\nAll tests passed\n");
    return failures ? 1 : 0;
}

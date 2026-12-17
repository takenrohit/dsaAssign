#include "OrderBook.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error("Test failed: " + message);
    }
}

void testBasicMatchAndNoCross() {
    OrderBook book;
    const auto b1 = book.placeOrder("T1", Side::Buy, 100.0, 10);
    const auto s1 = book.placeOrder("T2", Side::Sell, 105.0, 10);

    require(book.trades().empty(), "Spread 100/105 should not match");
    require(book.bestBid().has_value() && *book.bestBid() == 100.0, "Best bid should be 100");
    require(book.bestAsk().has_value() && *book.bestAsk() == 105.0, "Best ask should be 105");

    const auto b2 = book.placeOrder("T3", Side::Buy, 105.0, 10);
    require(book.trades().size() == 1, "Crossing buy at 105 should produce 1 trade");
    const auto& tr = book.trades()[0];
    require(tr.buyOrderId == b2 && tr.sellOrderId == s1, "Trade should link b2 and s1");
    require(tr.price == 105.0 && tr.quantity == 10, "Trade price/qty mismatch");

    require(book.getOrder(s1)->status == OrderStatus::Filled, "s1 should be Filled");
    require(book.getOrder(b2)->status == OrderStatus::Filled, "b2 should be Filled");
    require(book.getOrder(b1)->status == OrderStatus::Open, "b1 should still be Open");
    require(book.buyOrderCount() == 1 && book.sellOrderCount() == 0, "Heap counts mismatch");
}

void testPriceTimePriority() {
    OrderBook book;
    const auto b1 = book.placeOrder("T1", Side::Buy, 100.0, 10);
    const auto b2 = book.placeOrder("T2", Side::Buy, 100.0, 10);
    const auto b3 = book.placeOrder("T3", Side::Buy, 102.0, 10);

    // Sell 15 @ 99 should match b3 (10) first, then b1 (5, FIFO before b2).
    const auto s1 = book.placeOrder("T4", Side::Sell, 99.0, 15);
    require(book.trades().size() == 2, "Expected 2 trades");
    require(book.trades()[0].buyOrderId == b3 && book.trades()[0].quantity == 10, "b3 should fill first");
    require(book.trades()[1].buyOrderId == b1 && book.trades()[1].quantity == 5, "b1 should fill before b2");

    require(book.getOrder(s1)->status == OrderStatus::Filled, "s1 should be Filled");
    require(book.getOrder(b3)->status == OrderStatus::Filled, "b3 should be Filled");
    require(book.getOrder(b1)->status == OrderStatus::PartiallyFilled, "b1 should be PartiallyFilled");
    require(book.getOrder(b1)->remainingQty == 5, "b1 remainingQty should be 5");
    require(book.getOrder(b2)->status == OrderStatus::Open, "b2 should remain Open");
}

void testPartialFillsMultiStep() {
    OrderBook book;
    const auto s1 = book.placeOrder("Seller", Side::Sell, 100.0, 50);

    const auto b1 = book.placeOrder("B1", Side::Buy, 101.0, 20);
    require(book.getOrder(b1)->status == OrderStatus::Filled, "b1 filled");
    require(book.getOrder(s1)->status == OrderStatus::PartiallyFilled, "s1 partially filled");
    require(book.getOrder(s1)->remainingQty == 30, "s1 rem 30");

    const auto b2 = book.placeOrder("B2", Side::Buy, 100.5, 15);
    require(book.getOrder(b2)->status == OrderStatus::Filled, "b2 filled");
    require(book.getOrder(s1)->remainingQty == 15, "s1 rem 15");

    const auto b3 = book.placeOrder("B3", Side::Buy, 101.0, 25);
    require(book.getOrder(s1)->status == OrderStatus::Filled, "s1 now filled");
    require(book.getOrder(b3)->status == OrderStatus::PartiallyFilled, "b3 partially filled");
    require(book.getOrder(b3)->remainingQty == 10, "b3 rem 10");
    require(book.bestBid().has_value() && *book.bestBid() == 101.0, "b3 rests at bestBid 101.0");
    require(book.sellOrderCount() == 0, "sellHeap empty");
}

void testArbitraryCancellation() {
    OrderBook book;
    std::vector<std::uint64_t> ids;
    const double prices[] = {95.0, 102.0, 98.0, 105.0, 91.0, 101.0, 99.0, 103.0, 94.0, 100.0};
    for (int i = 0; i < 10; ++i) {
        ids.push_back(book.placeOrder("T", Side::Buy, prices[i], 10));
    }

    // Cancel top (105.0 -> ids[3]), a middle node (101.0 -> ids[5]), and a lower node (91.0 -> ids[4]).
    require(book.cancelOrder(ids[3]), "Cancel top order");
    require(book.cancelOrder(ids[5]), "Cancel middle order");
    require(book.cancelOrder(ids[4]), "Cancel lower order");

    require(!book.cancelOrder(ids[3]), "Re-cancelling should return false");
    require(!book.cancelOrder(999999), "Cancelling non-existent order should return false");
    require(book.getOrder(ids[3])->status == OrderStatus::Cancelled, "Status should be Cancelled");
    require(book.buyOrderCount() == 7, "7 buy orders should remain");
    require(*book.bestBid() == 103.0, "New best bid after cancelling 105 should be 103");

    // Match remaining orders in descending price order with a large sell.
    book.placeOrder("S", Side::Sell, 90.0, 100);
    require(book.buyOrderCount() == 0, "All 7 remaining buys (70 qty) should be filled");
    require(book.sellOrderCount() == 1, "Sell should have 30 qty remaining");

    // Verify trade prices are strictly non-increasing.
    const auto& tr = book.trades();
    require(tr.size() == 7, "7 trades expected");
    for (std::size_t i = 1; i < tr.size(); ++i) {
        require(tr[i - 1].price >= tr[i].price, "Trades must match highest buy price first");
    }
    // Cancelling an already filled order must fail.
    require(!book.cancelOrder(ids[7]), "Cannot cancel filled order");
}

void testIndexedHeapInvariantStress() {
    IndexedHeap<BuyComparator> heap;
    std::mt19937_64 rng(42);
    std::uniform_int_distribution<int> priceDist(90, 120);
    std::uniform_int_distribution<int> opDist(0, 9);

    auto cmpRef = [](const Order& a, const Order& b) {
        if (a.price != b.price) return a.price > b.price;
        return a.seq < b.seq;
    };
    std::set<Order, decltype(cmpRef)> ref(cmpRef);
    std::vector<Order> active;

    std::uint64_t nextId = 1;
    for (int step = 0; step < 3000; ++step) {
        int op = opDist(rng);
        if (op < 6 || heap.empty()) {
            Order o;
            o.id = nextId;
            o.seq = nextId;
            o.price = static_cast<double>(priceDist(rng));
            o.originalQty = 10;
            o.remainingQty = 10;
            ++nextId;

            heap.push(o);
            ref.insert(o);
            active.push_back(o);
        } else if (op < 8) {
            require(heap.top().id == ref.begin()->id, "Heap top mismatch against reference");
            const std::uint64_t topId = heap.top().id;
            heap.pop();
            ref.erase(ref.begin());
            for (std::size_t i = 0; i < active.size(); ++i) {
                if (active[i].id == topId) {
                    active[i] = active.back();
                    active.pop_back();
                    break;
                }
            }
        } else {
            std::uniform_int_distribution<std::size_t> idxDist(0, active.size() - 1);
            std::size_t pos = idxDist(rng);
            Order target = active[pos];
            require(heap.removeById(target.id), "removeById should succeed");
            ref.erase(target);
            active[pos] = active.back();
            active.pop_back();
        }

        require(heap.size() == ref.size(), "Heap size mismatch");
        if (!heap.empty()) {
            require(heap.top().id == ref.begin()->id, "Heap top invariant violated");
        }
    }
}

struct WorkloadOp {
    bool isCancel = false;
    std::uint64_t cancelTargetIndex = 0; // Index into placed order IDs
    Side side = Side::Buy;
    double price = 100.0;
    std::uint64_t qty = 1;
};

void runBenchmark(std::size_t numOrders, double cancelRatio, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<int> sideDist(0, 1);
    std::uniform_int_distribution<int> tickDist(180, 220); // 90.00 to 110.00 in 0.50 ticks
    std::uniform_int_distribution<std::uint64_t> qtyDist(1, 100);
    std::uniform_real_distribution<double> probDist(0.0, 1.0);

    std::vector<WorkloadOp> ops;
    ops.reserve(numOrders + static_cast<std::size_t>(numOrders * cancelRatio) + 16);

    std::size_t placedCount = 0;
    while (placedCount < numOrders) {
        if (placedCount > 10 && probDist(rng) < cancelRatio) {
            std::uniform_int_distribution<std::uint64_t> targetDist(0, placedCount - 1);
            ops.push_back(WorkloadOp{true, targetDist(rng), Side::Buy, 0.0, 0});
        } else {
            WorkloadOp op;
            op.isCancel = false;
            op.side = (sideDist(rng) == 0) ? Side::Buy : Side::Sell;
            op.price = tickDist(rng) * 0.5;
            op.qty = qtyDist(rng);
            ops.push_back(op);
            ++placedCount;
        }
    }

    OrderBook book;
    book.reserve(numOrders);
    std::vector<std::uint64_t> placedIds;
    placedIds.reserve(numOrders);

    const auto start = std::chrono::steady_clock::now();
    for (const auto& op : ops) {
        if (op.isCancel) {
            book.cancelOrder(placedIds[op.cancelTargetIndex]);
        } else {
            placedIds.push_back(book.placeOrder("Trader", op.side, op.price, op.qty));
        }
    }
    const auto end = std::chrono::steady_clock::now();

    const double elapsedMs = std::chrono::duration<double, std::milli>(end - start).count();
    const double elapsedSec = elapsedMs / 1000.0;
    const auto& st = book.stats();

    std::cout << "\n--- Benchmark: " << numOrders << " Orders (with "
              << (ops.size() - numOrders) << " cancel attempts) ---\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "  Elapsed time       : " << elapsedMs << " ms\n";
    std::cout << "  Order throughput   : " << (numOrders / elapsedSec) << " orders/sec\n";
    std::cout << "  Total ops/sec      : " << (ops.size() / elapsedSec) << " ops/sec\n";
    std::cout << "  Trades executed    : " << st.tradesExecuted << "\n";
    std::cout << "  Volume traded      : " << st.volumeTraded << "\n";
    std::cout << "  Orders filled      : " << st.ordersFilled << "\n";
    std::cout << "  Partial fill events: " << st.partialFillEvents << "\n";
    std::cout << "  Orders cancelled   : " << st.ordersCancelled << "\n";
    std::cout << "  Open buy / sell    : " << book.buyOrderCount()
              << " / " << book.sellOrderCount() << "\n";
}

std::string formatOptPrice(const std::optional<double>& p) {
    if (!p.has_value()) {
        return "NONE";
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << *p;
    return oss.str();
}

void runAlgorithmDemo100() {
    std::cout << "\n=== Algorithm Walkthrough: 100 Test Cases (Buy Max-Heap & Sell Min-Heap) ===\n";

    OrderBook book;
    std::vector<std::uint64_t> orderIds;
    orderIds.reserve(100);

    std::mt19937_64 rng(2026);
    std::uniform_int_distribution<int> sideDist(0, 1);
    std::uniform_int_distribution<int> tickDist(194, 208); // 97.00 .. 104.00 in 0.50 ticks
    std::uniform_int_distribution<std::uint64_t> qtyDist(5, 50);
    std::uniform_real_distribution<double> probDist(0.0, 1.0);

    struct DemoStep {
        bool isCancel = false;
        std::size_t cancelIdx = 0;
        Side side = Side::Buy;
        double price = 100.0;
        std::uint64_t qty = 10;
    };

    std::vector<DemoStep> steps;
    steps.reserve(100);

    // Cases 1-10: Seed non-crossing buy & sell orders into the two heaps.
    steps.push_back({false, 0, Side::Buy,  97.0, 20});
    steps.push_back({false, 0, Side::Buy,  99.0, 15});
    steps.push_back({false, 0, Side::Buy,  98.5, 10});
    steps.push_back({false, 0, Side::Buy,  99.5, 25});
    steps.push_back({false, 0, Side::Buy,  99.5, 10}); // FIFO tie at 99.5
    steps.push_back({false, 0, Side::Sell, 103.0, 20});
    steps.push_back({false, 0, Side::Sell, 101.0, 15});
    steps.push_back({false, 0, Side::Sell, 102.0, 10});
    steps.push_back({false, 0, Side::Sell, 100.5, 30});
    steps.push_back({false, 0, Side::Sell, 100.5, 15}); // FIFO tie at 100.5

    // Cases 11-15: Exact match, multi-order sweep & partial fill.
    steps.push_back({false, 0, Side::Buy,  100.5, 20}); // Partial fill on Sell #9 (30 -> 10)
    steps.push_back({false, 0, Side::Buy,  101.0, 30}); // Sweeps Sell #9 (10), #10 (15), #7 (5 of 15)
    steps.push_back({false, 0, Side::Sell,  99.5, 30}); // Sweeps Buy #4 (25) and Buy #5 (5 of 10)
    steps.push_back({false, 0, Side::Buy,   99.5, 15}); // Rests at BestBid 99.5
    steps.push_back({false, 0, Side::Sell, 101.0, 10}); // Rests at BestAsk 101.0

    // Cases 16-20: Arbitrary cancellations (middle, top, already filled, non-top sell).
    steps.push_back({true, 2,  Side::Buy, 0.0, 0}); // Cancel Buy #3 (98.5, inside heap)
    steps.push_back({true, 4,  Side::Buy, 0.0, 0}); // Cancel Buy #5 (99.5, top of Buy heap)
    steps.push_back({true, 3,  Side::Buy, 0.0, 0}); // Attempt cancel Buy #4 (already filled -> rejected)
    steps.push_back({true, 7,  Side::Buy, 0.0, 0}); // Cancel Sell #8 (102.0, inside Sell heap)
    steps.push_back({true, 5,  Side::Buy, 0.0, 0}); // Cancel Sell #6 (103.0, leaf of Sell heap)

    // Cases 21-100: Deterministic mixed stream of buys, sells, and arbitrary cancels.
    std::size_t simulatedOrderCount = 15;
    for (int i = 21; i <= 100; ++i) {
        if (probDist(rng) < 0.18) {
            std::uniform_int_distribution<std::size_t> targetDist(0, simulatedOrderCount - 1);
            steps.push_back({true, targetDist(rng), Side::Buy, 0.0, 0});
        } else {
            steps.push_back({
                false,
                0,
                (sideDist(rng) == 0) ? Side::Buy : Side::Sell,
                tickDist(rng) * 0.5,
                qtyDist(rng)
            });
            ++simulatedOrderCount;
        }
    }

    std::cout << std::fixed << std::setprecision(2);
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto& s = steps[i];
        const std::size_t tradesBefore = book.trades().size();

        std::cout << "[Case " << std::setw(3) << std::setfill('0') << (i + 1)
                  << "/100] " << std::setfill(' ');

        if (s.isCancel) {
            const std::uint64_t targetId = orderIds[s.cancelIdx];
            const bool ok = book.cancelOrder(targetId);
            std::cout << "CANCEL #" << std::setw(2) << targetId << " -> "
                      << (ok ? "CANCELLED (O(log N) heap removal)" : "REJECTED (not active)");
        } else {
            const std::uint64_t id = book.placeOrder("Demo", s.side, s.price, s.qty);
            orderIds.push_back(id);
            const std::size_t tradesAfter = book.trades().size();

            std::cout << (s.side == Side::Buy ? "BUY " : "SELL")
                      << " #" << std::setw(2) << id
                      << " qty=" << std::setw(2) << s.qty
                      << " @ " << std::setw(6) << s.price << " -> ";

            if (tradesAfter == tradesBefore) {
                std::cout << "RESTED in " << (s.side == Side::Buy ? "BuyMaxHeap" : "SellMinHeap");
            } else {
                const std::size_t count = tradesAfter - tradesBefore;
                std::cout << count << " TRADE(S): ";
                for (std::size_t t = tradesBefore; t < tradesAfter; ++t) {
                    const auto& tr = book.trades()[t];
                    if (t > tradesBefore) std::cout << "; ";
                    std::cout << "[B#" << tr.buyOrderId << " x S#" << tr.sellOrderId
                              << " qty=" << tr.quantity << " @ " << tr.price << "]";
                }
                const auto ord = book.getOrder(id);
                if (ord.has_value() && ord->status == OrderStatus::PartiallyFilled) {
                    std::cout << " (incoming PARTIAL rem=" << ord->remainingQty << ")";
                }
            }
        }

        // Verify book invariant: no uncrossed trade remains possible.
        if (book.bestBid().has_value() && book.bestAsk().has_value()) {
            require(*book.bestBid() < *book.bestAsk(), "Uncrossed invariant violated");
        }

        std::cout << " | BestBid=" << formatOptPrice(book.bestBid())
                  << " BestAsk=" << formatOptPrice(book.bestAsk())
                  << " | Heaps(B:" << book.buyOrderCount()
                  << ", S:" << book.sellOrderCount() << ")\n";
    }

    const auto& st = book.stats();
    std::cout << "\n--- 100-Case Demo Summary ---\n";
    std::cout << "  Orders placed      : " << st.ordersPlaced << "\n";
    std::cout << "  Trades executed    : " << st.tradesExecuted << "\n";
    std::cout << "  Volume traded      : " << st.volumeTraded << "\n";
    std::cout << "  Orders filled      : " << st.ordersFilled << "\n";
    std::cout << "  Partial fill events: " << st.partialFillEvents << "\n";
    std::cout << "  Orders cancelled   : " << st.ordersCancelled << "\n";
    std::cout << "  Open buy / sell    : " << book.buyOrderCount()
              << " / " << book.sellOrderCount() << "\n";
}

} // namespace

int main() {
    try {
        testBasicMatchAndNoCross();
        testPriceTimePriority();
        testPartialFillsMultiStep();
        testArbitraryCancellation();
        testIndexedHeapInvariantStress();
        std::cout << "All unit tests passed.\n";

        runAlgorithmDemo100();

        runBenchmark(10'000, 0.20, 12345);
        runBenchmark(100'000, 0.20, 67890);
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}

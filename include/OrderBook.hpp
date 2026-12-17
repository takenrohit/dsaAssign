#pragma once

#include "IndexedHeap.hpp"
#include "Order.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct BuyComparator {
    bool operator()(const Order& a, const Order& b) const noexcept {
        if (a.price != b.price) {
            return a.price > b.price; // Max-heap on price
        }
        return a.seq < b.seq; // FIFO tie-breaker
    }
};

struct SellComparator {
    bool operator()(const Order& a, const Order& b) const noexcept {
        if (a.price != b.price) {
            return a.price < b.price; // Min-heap on price
        }
        return a.seq < b.seq; // FIFO tie-breaker
    }
};

struct ExchangeStats {
    std::uint64_t ordersPlaced = 0;
    std::uint64_t ordersFilled = 0;
    std::uint64_t partialFillEvents = 0;
    std::uint64_t ordersCancelled = 0;
    std::uint64_t tradesExecuted = 0;
    std::uint64_t volumeTraded = 0;
};

class OrderBook {
public:
    OrderBook() = default;

    void reserve(std::size_t expectedOrders);

    std::uint64_t placeOrder(const std::string& traderId,
                               Side side,
                               double price,
                               std::uint64_t quantity);

    bool cancelOrder(std::uint64_t orderId);

    std::optional<Order> getOrder(std::uint64_t orderId) const;

    std::optional<double> bestBid() const;
    std::optional<double> bestAsk() const;

    std::size_t buyOrderCount() const noexcept { return buyHeap_.size(); }
    std::size_t sellOrderCount() const noexcept { return sellHeap_.size(); }

    const std::vector<Trade>& trades() const noexcept { return trades_; }
    const ExchangeStats& stats() const noexcept { return stats_; }

private:
    IndexedHeap<BuyComparator> buyHeap_;
    IndexedHeap<SellComparator> sellHeap_;
    std::unordered_map<std::uint64_t, Order> closedOrders_;
    std::vector<Trade> trades_;
    ExchangeStats stats_;

    std::uint64_t nextOrderId_ = 1;
    std::uint64_t nextSeq_ = 1;
    std::uint64_t nextTradeSeq_ = 1;

    void matchOrders();
};

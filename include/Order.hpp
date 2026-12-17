#pragma once

#include <cstdint>
#include <string>

enum class Side {
    Buy,
    Sell
};

enum class OrderStatus {
    Open,
    PartiallyFilled,
    Filled,
    Cancelled
};

struct Order {
    std::uint64_t id = 0;
    std::uint64_t seq = 0;          // Monotonic sequence number for FIFO tie-breaking
    std::string traderId;
    Side side = Side::Buy;
    double price = 0.0;
    std::uint64_t originalQty = 0;
    std::uint64_t remainingQty = 0;
    OrderStatus status = OrderStatus::Open;
};

struct Trade {
    std::uint64_t buyOrderId = 0;
    std::uint64_t sellOrderId = 0;
    double price = 0.0;
    std::uint64_t quantity = 0;
    std::uint64_t seq = 0;
};

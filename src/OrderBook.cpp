#include "OrderBook.hpp"

#include <algorithm>
#include <stdexcept>

void OrderBook::reserve(std::size_t expectedOrders) {
    buyHeap_.reserve(expectedOrders / 2 + 16);
    sellHeap_.reserve(expectedOrders / 2 + 16);
    closedOrders_.reserve(expectedOrders);
    trades_.reserve(expectedOrders);
}

std::uint64_t OrderBook::placeOrder(const std::string& traderId,
                                    Side side,
                                    double price,
                                    std::uint64_t quantity) {
    if (price <= 0.0) {
        throw std::invalid_argument("Order price must be positive");
    }
    if (quantity == 0) {
        throw std::invalid_argument("Order quantity must be positive");
    }

    Order order;
    order.id = nextOrderId_++;
    order.seq = nextSeq_++;
    order.traderId = traderId;
    order.side = side;
    order.price = price;
    order.originalQty = quantity;
    order.remainingQty = quantity;
    order.status = OrderStatus::Open;

    if (side == Side::Buy) {
        buyHeap_.push(order);
    } else {
        sellHeap_.push(order);
    }

    ++stats_.ordersPlaced;
    matchOrders();
    return order.id;
}

void OrderBook::matchOrders() {
    while (!buyHeap_.empty() && !sellHeap_.empty()) {
        Order& bestBuy = buyHeap_.topMutable();
        Order& bestSell = sellHeap_.topMutable();

        if (bestBuy.price < bestSell.price) {
            break;
        }

        const std::uint64_t tradedQty = std::min(bestBuy.remainingQty, bestSell.remainingQty);
        // Standard price-time priority: execute at the resting (earlier) order's price.
        const double execPrice = (bestBuy.seq < bestSell.seq) ? bestBuy.price : bestSell.price;

        trades_.push_back(Trade{
            bestBuy.id,
            bestSell.id,
            execPrice,
            tradedQty,
            nextTradeSeq_++
        });

        ++stats_.tradesExecuted;
        stats_.volumeTraded += tradedQty;

        bestBuy.remainingQty -= tradedQty;
        bestSell.remainingQty -= tradedQty;

        const bool buyFilled = (bestBuy.remainingQty == 0);
        const bool sellFilled = (bestSell.remainingQty == 0);

        if (buyFilled) {
            bestBuy.status = OrderStatus::Filled;
            closedOrders_.emplace(bestBuy.id, bestBuy);
            buyHeap_.pop();
            ++stats_.ordersFilled;
        } else {
            bestBuy.status = OrderStatus::PartiallyFilled;
            ++stats_.partialFillEvents;
        }

        if (sellFilled) {
            bestSell.status = OrderStatus::Filled;
            closedOrders_.emplace(bestSell.id, bestSell);
            sellHeap_.pop();
            ++stats_.ordersFilled;
        } else {
            bestSell.status = OrderStatus::PartiallyFilled;
            ++stats_.partialFillEvents;
        }
    }
}

bool OrderBook::cancelOrder(std::uint64_t orderId) {
    if (const Order* buyOrder = buyHeap_.find(orderId)) {
        Order cancelled = *buyOrder;
        cancelled.status = OrderStatus::Cancelled;
        closedOrders_.emplace(orderId, std::move(cancelled));
        buyHeap_.removeById(orderId);
        ++stats_.ordersCancelled;
        return true;
    }

    if (const Order* sellOrder = sellHeap_.find(orderId)) {
        Order cancelled = *sellOrder;
        cancelled.status = OrderStatus::Cancelled;
        closedOrders_.emplace(orderId, std::move(cancelled));
        sellHeap_.removeById(orderId);
        ++stats_.ordersCancelled;
        return true;
    }

    return false;
}

std::optional<Order> OrderBook::getOrder(std::uint64_t orderId) const {
    if (const Order* buyOrder = buyHeap_.find(orderId)) {
        return *buyOrder;
    }
    if (const Order* sellOrder = sellHeap_.find(orderId)) {
        return *sellOrder;
    }
    auto it = closedOrders_.find(orderId);
    if (it != closedOrders_.end()) {
        return it->second;
    }
    return std::nullopt;
}

std::optional<double> OrderBook::bestBid() const {
    if (buyHeap_.empty()) {
        return std::nullopt;
    }
    return buyHeap_.top().price;
}

std::optional<double> OrderBook::bestAsk() const {
    if (sellHeap_.empty()) {
        return std::nullopt;
    }
    return sellHeap_.top().price;
}

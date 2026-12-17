#pragma once

#include "Order.hpp"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

/**
 * Binary heap of Orders with O(1) lookup by order ID and O(log N) arbitrary deletion.
 *
 * HigherPriority(a, b) must return true iff `a` has strictly higher priority
 * than `b` (i.e., `a` should sit closer to the root than `b`).
 */
template <typename HigherPriority>
class IndexedHeap {
public:
    explicit IndexedHeap(HigherPriority comp = HigherPriority{})
        : comp_(std::move(comp)) {}

    bool empty() const noexcept { return heap_.empty(); }
    std::size_t size() const noexcept { return heap_.size(); }

    void reserve(std::size_t capacity) {
        heap_.reserve(capacity);
        pos_.reserve(capacity);
    }

    void clear() {
        heap_.clear();
        pos_.clear();
    }

    bool contains(std::uint64_t orderId) const {
        return pos_.find(orderId) != pos_.end();
    }

    const Order* find(std::uint64_t orderId) const {
        auto it = pos_.find(orderId);
        if (it == pos_.end()) {
            return nullptr;
        }
        return &heap_[it->second];
    }

    const Order& top() const {
        if (heap_.empty()) {
            throw std::out_of_range("IndexedHeap::top() called on empty heap");
        }
        return heap_.front();
    }

    // Allows updating non-key fields (e.g. remainingQty, status) in O(1).
    Order& topMutable() {
        if (heap_.empty()) {
            throw std::out_of_range("IndexedHeap::topMutable() called on empty heap");
        }
        return heap_.front();
    }

    void push(const Order& order) {
        if (contains(order.id)) {
            throw std::invalid_argument("Duplicate order ID in heap");
        }
        std::size_t idx = heap_.size();
        heap_.push_back(order);
        pos_[order.id] = idx;
        siftUp(idx);
    }

    void pop() {
        if (heap_.empty()) {
            throw std::out_of_range("IndexedHeap::pop() called on empty heap");
        }
        removeAt(0);
    }

    bool removeById(std::uint64_t orderId) {
        auto it = pos_.find(orderId);
        if (it == pos_.end()) {
            return false;
        }
        removeAt(it->second);
        return true;
    }

    const std::vector<Order>& rawData() const noexcept { return heap_; }

private:
    std::vector<Order> heap_;
    std::unordered_map<std::uint64_t, std::size_t> pos_;
    HigherPriority comp_;

    void swapNodes(std::size_t i, std::size_t j) {
        if (i == j) return;
        std::swap(heap_[i], heap_[j]);
        pos_[heap_[i].id] = i;
        pos_[heap_[j].id] = j;
    }

    // Returns true if element at idx moved up.
    bool siftUp(std::size_t idx) {
        bool moved = false;
        while (idx > 0) {
            std::size_t parent = (idx - 1) / 2;
            if (comp_(heap_[idx], heap_[parent])) {
                swapNodes(idx, parent);
                idx = parent;
                moved = true;
            } else {
                break;
            }
        }
        return moved;
    }

    void siftDown(std::size_t idx) {
        const std::size_t n = heap_.size();
        while (true) {
            std::size_t left = 2 * idx + 1;
            std::size_t right = left + 1;
            std::size_t best = idx;

            if (left < n && comp_(heap_[left], heap_[best])) {
                best = left;
            }
            if (right < n && comp_(heap_[right], heap_[best])) {
                best = right;
            }
            if (best == idx) {
                break;
            }
            swapNodes(idx, best);
            idx = best;
        }
    }

    void removeAt(std::size_t idx) {
        const std::uint64_t removedId = heap_[idx].id;
        const std::size_t lastIdx = heap_.size() - 1;

        if (idx != lastIdx) {
            swapNodes(idx, lastIdx);
        }
        pos_.erase(removedId);
        heap_.pop_back();

        if (idx < heap_.size()) {
            if (!siftUp(idx)) {
                siftDown(idx);
            }
        }
    }
};

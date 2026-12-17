# Stock Exchange Order Matching System (Problem 32)

C++17 implementation of a stock exchange order matching engine using **indexed binary heaps** (a max-heap for buy orders and a min-heap for sell orders) with price-time priority, partial fills, and $O(\log N)$ arbitrary order cancellation.

## Architecture & Data Structures

- **`include/Order.hpp`**: Defines `Side`, `OrderStatus`, `Order`, and `Trade`.
- **`include/IndexedHeap.hpp`**: Custom binary heap with an `std::unordered_map<uint64_t, size_t>` index map (`pos_`) tracking each active order's position in the heap array:
  - `top()`: $O(1)$
  - `push()`: $O(\log N)$
  - `pop()`: $O(\log N)$
  - `removeById(orderId)` (arbitrary cancel at root, internal node, or leaf): $O(\log N)$ average
  - `find(orderId)` / `contains(orderId)`: $O(1)$ average
- **`include/OrderBook.hpp` & `src/OrderBook.cpp`**:
  - **Buy Max-Heap** (`BuyComparator`): Highest `price` first, FIFO (`seq`) on ties.
  - **Sell Min-Heap** (`SellComparator`): Lowest `price` first, FIFO (`seq`) on ties.
  - **Matching (`matchOrders`)**: Matches whenever `bestBid >= bestAsk`, executing `min(buy.remainingQty, sell.remainingQty)` at the resting (earlier `seq`) order's price, supporting partial fills and keeping unfilled remainders in the heap.
- **`src/main.cpp`**: Correctness test suite + 10,000-order and 100,000-order benchmarks.

## Build & Run

```powershell
g++ -O3 -std=c++17 -Wall -Wextra -Werror -Iinclude src/OrderBook.cpp src/main.cpp -o exchange.exe
.\exchange.exe
```

## Verified Results

- **10,000 orders** (with 2,448 cancel attempts): **6.32 ms** (~1,581,928 orders/sec)
- **100,000 orders** (with 25,084 cancel attempts): **68.63 ms** (~1,457,019 orders/sec)

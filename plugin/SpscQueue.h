// ROCK-MATE plugin shell — a fixed-size single-producer / single-consumer queue (message thread -> audio thread).
// Lock-free, no allocation after construction. A full queue refuses the push (the caller decides; a pad hit is dropped).
#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace rm {

template <typename T, std::size_t N>
class SpscQueue
{
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
public:
    bool push(const T& v) noexcept        // producer only
    {
        const std::size_t w = write.load(std::memory_order_relaxed);
        if (w - read.load(std::memory_order_acquire) >= N) return false;
        slots[w & (N - 1)] = v;
        write.store(w + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& out) noexcept             // consumer only
    {
        const std::size_t r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        out = slots[r & (N - 1)];
        read.store(r + 1, std::memory_order_release);
        return true;
    }
private:
    std::array<T, N> slots {};
    std::atomic<std::size_t> write { 0 }, read { 0 };
};

} // namespace rm

// The transposition table: what earlier searches found out about each position, by Zobrist hash.
//
// Every thread of a search reads and writes the same table without locks. A slot is two 64-bit numbers, the data and
// the position's hash XORed with the data. Two threads writing one slot at the same moment can leave it with one
// thread's data and the other's hash. The XOR then gives a hash that belongs to neither position, so the slot reads as
// "nothing known" and never as a wrong answer.
#ifndef CHESS_FROM_SCRATCH_TRANSPOSITION_H
#define CHESS_FROM_SCRATCH_TRANSPOSITION_H

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "move.h"

// What a stored score says about the real one.
enum Bound : std::uint8_t { BOUND_NONE = 0, BOUND_UPPER = 1, BOUND_LOWER = 2, BOUND_EXACT = 3 };

class TranspositionTable {
public:
    struct Entry {
        int score = 0;
        Move move; // the null move if none was found
        int depth = 0;
        Bound bound = BOUND_NONE;
    };

    // Uses the largest power of two of slots that fits in `megabytes`.
    explicit TranspositionTable(int megabytes) {
        const std::size_t bytes = static_cast<std::size_t>(std::max(1, megabytes)) * 1024 * 1024;
        std::size_t slots = 1;
        while (slots * 2 * sizeof(Slot) <= bytes) slots *= 2;
        slots_ = std::make_unique<Slot[]>(slots);
        mask_ = slots - 1;
    }

    // Forgets everything. Not while a search is running.
    void clear() {
        for (std::uint64_t i = 0; i <= mask_; ++i) {
            slots_[i].check.store(0, std::memory_order_relaxed);
            slots_[i].data.store(0, std::memory_order_relaxed);
        }
    }

    std::size_t size() const { return static_cast<std::size_t>(mask_) + 1; }

    std::optional<Entry> probe(std::uint64_t key) const {
        const Slot& slot = slots_[key & mask_];
        const std::uint64_t data = slot.data.load(std::memory_order_relaxed);
        if ((slot.check.load(std::memory_order_relaxed) ^ data) != key) return std::nullopt;
        const Entry entry = unpack(data);
        if (entry.bound == BOUND_NONE) return std::nullopt;
        return entry;
    }

    // `score` must fit in 16 bits. A null move keeps the one already known for the position.
    void store(std::uint64_t key, Entry entry) {
        entry.depth = std::clamp(entry.depth, 0, 255);
        // Keep deeper results for the same position; always replace a different position.
        if (const std::optional<Entry> old = probe(key)) {
            if (entry.depth < old->depth - 2 && entry.bound != BOUND_EXACT) return;
            if (entry.move.isNull()) entry.move = old->move;
        }
        const std::uint64_t data = pack(entry);
        Slot& slot = slots_[key & mask_];
        slot.check.store(key ^ data, std::memory_order_relaxed);
        slot.data.store(data, std::memory_order_relaxed);
    }

private:
    struct Slot {
        std::atomic<std::uint64_t> check{0}; // the hash XOR data
        std::atomic<std::uint64_t> data{0};
    };
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

    static std::uint64_t pack(const Entry& e) {
        return static_cast<std::uint64_t>(static_cast<std::uint16_t>(e.score)) |
               (static_cast<std::uint64_t>(e.move.raw()) << 16) | (static_cast<std::uint64_t>(e.depth) << 32) |
               (static_cast<std::uint64_t>(e.bound) << 40);
    }
    static Entry unpack(std::uint64_t data) {
        return {static_cast<std::int16_t>(data & 0xFFFF), Move::fromRaw(static_cast<std::uint16_t>(data >> 16)),
                static_cast<int>((data >> 32) & 0xFF), static_cast<Bound>((data >> 40) & 3)};
    }

    std::unique_ptr<Slot[]> slots_;
    std::uint64_t mask_ = 0;
};

#endif // CHESS_FROM_SCRATCH_TRANSPOSITION_H

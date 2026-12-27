#pragma once

// The rules of the plugin. No Windows calls here.

#include "training_levels.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace calories {

namespace tr = vise_menu::training;

// The day's calorie balance, -50 to 125 in the game. When the day ends, a balance
// below about -5 takes one weight level off and one of about 76 or more adds one.
inline constexpr float kLow = -50.0f;
inline constexpr float kHigh = 125.0f;

inline constexpr std::uintptr_t kOwnerHold = 0x58;  // != 0: the story or a mission locks body and weight
inline constexpr std::uintptr_t kEventList = 0x68;  // from the record's "character" field
inline constexpr int32_t kEventDayEnd = 2;          // present from the first meal or workout of the day

enum class Direction { Lower, Raise };

enum class Outcome {
    Done,
    DoneNoDay,    // written, but the game has not started the day yet (no meal or workout)
    AtLimit,      // already at the lowest / highest weight
    Locked,
    NotReady,     // record invalid, or changed while it was read
};

struct Result {
    Outcome outcome = Outcome::NotReady;
    float before = 0.0f;
    float after = 0.0f;
    int32_t tier = 0;
};

enum class Day { Unknown, Open, Closed };

[[nodiscard]] inline Day day_state(const tr::ArenaScanner& scan, std::uintptr_t field, const tr::ArenaOps& ops) noexcept {
    std::uintptr_t list = 0, data = 0;
    uint32_t count = 0, capacity = 0, stride = 0;
    if (!scan.load(field + kEventList, list, ops) || !scan.load(list + 0x08, data, ops) ||
        !scan.load(list + 0x10, count, ops) || !scan.load(data + 0x08, capacity, ops) ||
        !scan.load(data + 0x10, stride, ops) || stride != 8u || capacity > 64u || count > capacity) {
        return Day::Unknown;
    }
    for (uint32_t i = 0; i < count; ++i) {
        int32_t kind = 0;
        if (!scan.load(data + 0x28 + i * 8u + 4u, kind, ops)) return Day::Unknown;
        if (kind == kEventDayEnd) return Day::Open;
    }
    return Day::Closed;
}

[[nodiscard]] inline bool read(const tr::ArenaScanner& scan, int who, tr::Record& r, const tr::ArenaOps& ops) noexcept {
    std::uintptr_t field = 0, owner = 0;
    return scan.locate(who, r, field, owner, ops) && r.weight_change >= kLow && r.weight_change <= kHigh;
}

[[nodiscard]] inline Result apply(const tr::ArenaScanner& scan, int who, Direction dir, const tr::ArenaOps& ops) noexcept {
    Result out{};
    tr::Record r{};
    std::uintptr_t field = 0, owner = 0;
    uint32_t hold = 0;
    if (!ops.replace_bytes || !scan.locate(who, r, field, owner, ops) ||
        !scan.load(owner + kOwnerHold, hold, ops) ||
        !(r.weight_change >= kLow && r.weight_change <= kHigh) || r.weight_points < -1 || r.weight_points > 1) {
        return out;
    }
    out.before = out.after = r.weight_change;
    out.tier = r.weight;
    // At Lucia's strength level 5 the game has a single body, without weight levels.
    if (hold != 0u || r.strength.level > tr::kTopRegularLevel) {
        out.outcome = Outcome::Locked;
        return out;
    }
    const bool lower = dir == Direction::Lower;
    if (r.weight == (lower ? 0 : 3)) {
        out.outcome = Outcome::AtLimit;
        return out;
    }

    const float target = lower ? kLow : kHigh;
    if (r.weight_change != target &&
        !ops.replace_bytes(ops.ctx, field + offsetof(tr::Record, weight_change), &r.weight_change, &target, sizeof(target))) {
        return out;
    }
    // A change already pending the other way would cancel this one.
    if (r.weight_points == (lower ? 1 : -1)) {
        const int32_t none = 0;
        if (!ops.replace_bytes(ops.ctx, field + offsetof(tr::Record, weight_points), &r.weight_points, &none, sizeof(none))) {
            return out;
        }
    }
    float check = 0.0f;
    if (!scan.load(field + offsetof(tr::Record, weight_change), check, ops) || check != target) {
        return out;
    }
    out.after = check;
    out.outcome = day_state(scan, field, ops) == Day::Closed ? Outcome::DoneNoDay : Outcome::Done;
    return out;
}

} // namespace calories

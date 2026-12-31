#pragma once
// When to show what the other game sends, so that bodies move evenly although packets come unevenly or not at all. Pure math, checked by tests/lan_test.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <utility>

namespace metro_coop {
// The engine gives a state the time it came at, less half the round trip, and shows what was 50 ms ago. That way an uneven line made uneven steps, and over a slow
// one there was no state yet for the time to show, so bodies ran on by guess. This gives a state the time it was sent at, moved into our clock by as much as nearly
// all packets need to be there before the state ahead of them has been shown.
class SteadyClock {
public:
    // Once per packet; sent and now are game clocks in ms, the answer is in ours. lost: by how much ours has fallen behind in long frames, all in all
    uint32_t stamp(uint32_t sent, uint32_t now, uint32_t lost = 0) {
        const int gap = (int)(sent - last_), ours = (int)(now - seen_), age = (int)(now - sent);
        if (const int by = (int)(std::exchange(lost_, lost) - lost); by) {  // everything comes that much sooner from now on, and the time to show follows at 5/3 of its speed
            for (int& n : needs_) n += by;
            add_ += by, over_ = (std::max)(0.f, over_ - by), late_ = now;
        }
        over_ = (std::max)(0.f, over_ - 0.4f * std::clamp(gap, 0, 1000));
        const float was = add_;
        if (!count_ || gap < 0 || gap > 1000 || ours < 0 || ours > 1000) {  // a new line, level or checkpoint
            count_ = 1, needs_[0] = age - kShownBack, add_ = (float)age, over_ = 0;
        } else if (!gap) {  // the sender's clock stands still, in a pause
            add_ = (std::max)(add_, (float)age);
        } else {
            if (now - late_ > 250) needs_[count_++ % kKept] = (int)(now - last_) - kShownBack;  // what waited for our long frame to end tells nothing about the line
            const int n = (std::min)(count_, kKept);
            int sorted[kKept];
            std::copy_n(needs_, n, sorted);
            std::nth_element(sorted, sorted + n / 16, sorted + n, std::greater<int>());
            const float off = sorted[n / 16] - add_;  // up fast, down slowly, and never so fast that a state gets before the last one
            add_ += off > 250 ? off : off > 0 ? off * (std::min)(1.f, gap / 150.f) : (std::max)(off * gap / 2000, gap * -0.5f);
        }
        over_ = std::clamp(over_ + was - add_, 0.f, over_);  // the packets are as late as ever: the other clock has lost that time, too
        last_ = sent, seen_ = now;
        return sent + (int)(add_ + over_);
    }

private:
    static constexpr int kShownBack = 50, kKept = 64;  // ms; packets, about 2 s
    int needs_[kKept] = {}, count_ = 0;
    uint32_t last_ = 0, seen_ = 0, lost_ = 0, late_ = 0;
    float add_ = 0, over_ = 0;
};

// Two states of a creature, ms apart: has it been put elsewhere? A librarian's leap gets to 30 m/s, a script's jump starts at 60, and nobody turns that fast.
// The host may have sent a picture from the middle of the change, so what follows at once (again) belongs to it.
inline bool is_cut(float metres, float radians, uint32_t ms, bool again) {
    return metres > (again ? 0.3f : (std::max)(1.f, 0.04f * ms)) || fabsf(remainderf(radians, 6.2831853f)) > (std::max)(1.f, 0.03f * ms);
}
// Two states of a player, ms apart: no legs and no fall did that, a scene has put them there
inline bool is_put(float x, float z, uint32_t ms) { return hypotf(x, z) > (std::max)(0.4f, 0.012f * ms); }
}  // namespace metro_coop

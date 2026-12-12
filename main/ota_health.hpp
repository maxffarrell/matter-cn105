#pragma once

#include <cstdint>

namespace app::recovery {
// Called on the Matter event thread for each CN105 publication.
class HealthWindow {
public:
    bool observe(int64_t now_us, uint32_t frames, bool healthy) {
        if (!healthy) {
            started_ = false;
            return false;
        }
        if (started_ && frames == last_frame_) return false;
        if (!started_ || now_us - last_us_ > 5000000) {
            started_ = true;
            since_us_ = now_us;
        }
        last_frame_ = frames;
        last_us_ = now_us;
        return now_us - since_us_ >= 30000000;
    }

private:
    bool started_ = false;
    int64_t since_us_ = 0;
    int64_t last_us_ = 0;
    uint32_t last_frame_ = 0;
};
}

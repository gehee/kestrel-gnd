// Host test of the reactive HUD on the flight controller's gyro (MSP_RAW_IMU, a unit with no
// camera IMU: the Lite+, the P1 Air), in each firmware's units: MSP_FC_VARIANT says which -
// Betaflight sends its gyro chip's counts (16.4 a deg/s), INAV deg/s. The same turn moves the HUD
// the same way under either; Betaflight's counts taken as deg/s (as before) moved it far more.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include "msp/msp_osd.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// MSP_RAW_IMU: accelerometer (level, 512 a g), then gyro roll, pitch, yaw - little-endian int16.
static void raw_imu(MspOsd& o, int16_t yaw) {
    const int16_t v[9] = { 0, 0, 512, 0, 0, yaw, 0, 0, 0 };
    uint8_t p[18];
    for (int i = 0; i < 9; i++) { p[2 * i] = (uint8_t)(v[i] & 0xff); p[2 * i + 1] = (uint8_t)((uint16_t)v[i] >> 8); }
    o.handle_msp_frame(102, p, sizeof p);
}

int main() {
    MspOsd bf, inav, bf_low;
    bf.handle_msp_frame(2, (const uint8_t*)"BTFL", 4);
    inav.handle_msp_frame(2, (const uint8_t*)"INAV", 4);
    bf_low.handle_msp_frame(2, (const uint8_t*)"BTFL", 4);
    // Turning left at 100 deg/s for 300 ms (Betaflight's yaw: + nose left), 50 readings a second.
    float x[3] = {0, 0, 0};
    for (int i = 0; i < 15; i++) {
        raw_imu(bf, (int16_t)std::lround(100 * 16.4));
        raw_imu(inav, 100);
        raw_imu(bf_low, 100);           // 100 counts: 6 deg/s on Betaflight
        float dy, bank;
        bool moving;
        bf.get_hud_offset(x[0], dy, bank, 1.0f, moving);
        inav.get_hud_offset(x[1], dy, bank, 1.0f, moving);
        bf_low.get_hud_offset(x[2], dy, bank, 1.0f, moving);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::printf("HUD sideways after 300 ms at 100 deg/s: Betaflight %.4f, INAV %.4f; 6 deg/s %.4f\n", x[0], x[1], x[2]);
    CHECK(std::fabs(x[0]) > 0.005f);                                      // it moves
    CHECK(std::fabs(x[0] - x[1]) < 0.15f * std::fabs(x[0]));              // the same turn, the same move
    CHECK(std::fabs(x[2]) < 0.2f * std::fabs(x[0]));                      // 100 counts is a small turn
    std::printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}

#include "../main/ota_health.hpp"
#include "../main/energy.hpp"
#include "cn105/protocol.hpp"
#include "cn105/session.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
int failures = 0;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #expression "\n"; ++failures; \
} } while (false)

void feed(cn105::FrameParser &parser, const std::vector<uint8_t> &bytes, std::optional<cn105::Frame> &result) {
    for (uint8_t byte : bytes) {
        auto frame = parser.feed(byte);
        if (frame) result = frame;
    }
}

std::vector<uint8_t> response(uint8_t command, std::array<uint8_t, 16> payload) {
    std::vector<uint8_t> bytes{0xFC, command, 0x01, 0x30, 0x10};
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    bytes.push_back(cn105::checksum(bytes.data(), bytes.size()));
    return bytes;
}

void test_protocol() {
    const auto connect = cn105::make_connect_request();
    CHECK(connect == (std::array<uint8_t, 8>{0xFC, 0x5A, 0x01, 0x30, 0x02, 0xCA, 0x01, 0xA8}));
    CHECK(cn105::encode_temperature(19.5f) == 0xA7);
    CHECK(std::fabs(cn105::decode_temperature(0x1C, 0xA7) - 19.5f) < 0.001f);

    cn105::ControlRequest control;
    control.power = cn105::Power::On;
    control.mode = cn105::Mode::Heat;
    control.target_temperature_c = 21.5f;
    const auto packet = cn105::make_control_request(control);
    CHECK(packet.has_value());
    CHECK((*packet)[6] == 0x07);
    CHECK((*packet)[8] == 0x01);
    CHECK((*packet)[9] == 0x01);
    CHECK((*packet)[19] == 0xAB);
    CHECK((*packet)[21] == cn105::checksum(packet->data(), 21));
}

void test_parser_and_decoding() {
    cn105::FrameParser parser;
    std::array<uint8_t, 16> settings{0x02,0x00,0x00,0x01,0x01,0x1A,0x03,0x07,0,0,0x03,0xAB,0,0,0,0};
    auto bytes = response(0x62, settings);
    std::optional<cn105::Frame> frame;
    feed(parser, {0x00, 0x55, 0xAA}, frame);
    feed(parser, bytes, frame);
    CHECK(frame.has_value());
    cn105::State state;
    CHECK(cn105::apply_response(*frame, state));
    CHECK(state.power == cn105::Power::On);
    CHECK(state.mode == cn105::Mode::Heat);
    CHECK(state.fan == cn105::Fan::Speed2);
    CHECK(state.vane == cn105::Vane::Swing);
    CHECK(state.target_temperature_c && std::fabs(*state.target_temperature_c - 21.5f) < 0.001f);

    bytes.back() ^= 0x01;
    frame.reset();
    feed(parser, bytes, frame);
    CHECK(!frame.has_value());
    CHECK(parser.last_checksum_failed());

    std::array<uint8_t, 16> room{0x03,0,0,0x0D,0,0,0xAE,0,0,0,0,0,0,0,0,0};
    auto room_bytes = response(0x62, room);
    feed(parser, room_bytes, frame);
    CHECK(frame.has_value());
    CHECK(cn105::apply_response(*frame, state));
    CHECK(state.room_temperature_c && std::fabs(*state.room_temperature_c - 23.0f) < 0.001f);

    std::array<uint8_t, 16> status{0x06,0,0,0x2A,0x01,0x01,0xF4,0x00,0x7B,0,0,0,0,0,0,0};
    auto status_bytes = response(0x62, status);
    feed(parser, status_bytes, frame);
    CHECK(frame.has_value());
    CHECK(cn105::apply_response(*frame, state));
    CHECK(state.operating && *state.operating);
    CHECK(state.compressor_frequency_hz && *state.compressor_frequency_hz == 42);
    CHECK(state.input_power_w && *state.input_power_w == 500);
    CHECK(state.energy_wh && *state.energy_wh == 12300);
}

void test_unknown_values_do_not_overwrite() {
    cn105::State state;
    state.mode = cn105::Mode::Cool;
    std::array<uint8_t, 16> settings{0x02,0,0,0x01,0xFF,0x1A,0x09,0x06,0,0,0,0xAB,0,0,0,0};
    cn105::Frame frame{0x62, 16, settings};
    CHECK(cn105::apply_response(frame, state));
    CHECK(state.mode == cn105::Mode::Cool);
    CHECK(!state.fan.has_value());
    CHECK(!state.vane.has_value());
}

struct SessionFixture {
    std::vector<std::vector<uint8_t>> writes;
    cn105::Session session{[this](const uint8_t *data, size_t size) { writes.emplace_back(data, data + size); }, {}};

    void receive(uint8_t command, std::array<uint8_t, 16> payload, uint64_t time) {
        for (uint8_t byte : response(command, payload)) session.feed(byte, time);
    }

    void connect(uint64_t time) {
        receive(0x7A, {}, time);
        CHECK(!session.state().connected);
        session.tick(time + 250);
        CHECK(writes.back()[1] == 0x42 && writes.back()[5] == 0x02);
        receive(0x62, {0x02, 0, 0, 0, 1}, time + 300);
        CHECK(session.state().connected && session.state().power == cn105::Power::Off);
    }
};

void test_energy() {
    using namespace app::energy;
    SessionFixture fixture;
    auto &session = fixture.session;
    const auto &state = session.state();
    session.start(0);
    fixture.connect(50);
    CHECK(!active_power_mw(state) && !imported_energy_mwh(state));
    fixture.receive(0x62, {0x06, 0, 0, 42, 1, 1, 244, 0, 123}, 400);
    CHECK(active_power_mw(state) == 500000);
    CHECK(imported_energy_mwh(state) == 12300000);
    fixture.receive(0x62, {0x06, 0, 0, 42, 1, 255, 255, 255, 255}, 410);
    CHECK(active_power_mw(state) == 65535000);
    CHECK(imported_energy_mwh(state) == 6553500000LL);
    fixture.receive(0x62, {0x06}, 420);
    CHECK(active_power_mw(state) == 0 && imported_energy_mwh(state) == 0);
    fixture.receive(0x62, {0x06, 0, 0, 0, 0, 0, 12, 0, 2}, 430);
    CHECK(active_power_mw(state) == 12000); // Standby still draws power.
    for (auto time : {600, 2100, 3600, 5100}) session.tick(time);
    CHECK(!state.connected && !active_power_mw(state));
    session.tick(7100);
    fixture.connect(7150);
    CHECK(!active_power_mw(state) && imported_energy_mwh(state) == 200000);
    for (const auto &packet : fixture.writes) CHECK(packet[1] != 0x41);
}

void test_session() {
    SessionFixture fixture;
    auto &[writes, session] = fixture;
    session.start(0);
    CHECK(writes.size() == 1 && writes.back()[1] == 0x5A);
    cn105::ControlRequest on;
    on.power = cn105::Power::On;
    CHECK(!session.enqueue(on, 350));
    fixture.receive(0x7A, {}, 50);
    CHECK(!session.enqueue(on, 350));
    session.tick(300);
    CHECK(writes.back()[1] == 0x42 && writes.back()[5] == 0x02);
    fixture.receive(0x62, {0x02, 0, 0, 0, 1}, 350);
    CHECK(session.enqueue(on, 350));
    session.tick(600);
    CHECK(writes.back()[1] == 0x41);
    fixture.receive(0x61, {}, 650);
    session.tick(900);
    CHECK(writes.back()[1] == 0x42 && writes.back()[5] == 0x02);

    const auto info_request = writes.back();
    session.tick(2400);
    CHECK(writes.back() == info_request);
    CHECK(session.state().timeouts == 1);
    session.tick(3900);
    CHECK(writes.back() == info_request);
    CHECK(session.state().timeouts == 2);
}

void test_power_on_is_not_retried() {
    SessionFixture fixture;
    auto &[writes, session] = fixture;
    session.start(0);
    fixture.connect(50);

    cn105::ControlRequest heat;
    heat.power = cn105::Power::On;
    heat.mode = cn105::Mode::Heat;
    CHECK(session.enqueue(heat, 350));
    session.tick(600);
    CHECK(writes.back()[1] == 0x41 && writes.back()[8] == 0x01);
    const size_t write_count = writes.size();

    // The unit may have started and then been turned off before we time out.
    session.tick(2100);
    CHECK(!session.state().connected && writes.size() == write_count);
    session.tick(4100);
    CHECK(writes.back()[1] == 0x5A);
    fixture.connect(4150);
    session.tick(4700);
    CHECK(writes.back()[1] == 0x42);
}

void test_queued_start_is_discarded_on_disconnect() {
    SessionFixture fixture;
    auto &[writes, session] = fixture;
    session.start(0);
    fixture.connect(50);
    session.tick(600);
    const auto poll = writes.back();
    CHECK(poll[1] == 0x42 && poll[5] == 0x03);
    cn105::ControlRequest on;
    on.power = cn105::Power::On;
    CHECK(session.enqueue(on, 350));

    session.tick(2100);
    fixture.receive(0x62, {0x06}, 2150);  // An unrelated response does not confirm the pending poll.
    session.tick(3600);
    CHECK(writes.back() == poll);
    const size_t write_count = writes.size();
    session.tick(5100);
    CHECK(!session.state().connected && writes.size() == write_count);
    CHECK(!session.enqueue(on, 350));

    session.tick(7100);
    CHECK(writes.back()[1] == 0x5A);
    fixture.connect(7150);
    session.tick(7700);
    CHECK(writes.back()[1] == 0x42);
    CHECK(session.enqueue(on, 7700));  // A new request after reconnect still works.
    fixture.receive(0x62, {0x03}, 7750);
    session.tick(8000);
    CHECK(writes.back()[1] == 0x41 && writes.back()[8] == 0x01);
}
void test_start_intent() {
    cn105::ControlRequest start, stop, fan;
    start.power = cn105::Power::On;
    start.mode = cn105::Mode::Heat;
    stop.power = cn105::Power::Off;
    fan.fan = cn105::Fan::Speed2;
    enum Scenario { StopWins, PollTimeout, Expired, RemoteStop, Duplicate, ChangeMode, RemoteCycle };
    for (const auto scenario : {StopWins, PollTimeout, Expired, RemoteStop, Duplicate, ChangeMode, RemoteCycle}) {
        SessionFixture fixture;
        auto &[writes, session] = fixture;
        session.start(0);
        fixture.connect(50);
        if (scenario == StopWins) {
            CHECK(session.enqueue(start, 350));
            CHECK(session.enqueue(stop, 400));
            CHECK(!session.enqueue(start, 450));
            session.tick(600);
            CHECK(writes.back()[1] == 0x41 && writes.back()[6] == 1 && writes.back()[8] == 0);
        } else if (scenario == PollTimeout) {
            session.tick(600);
            CHECK(session.enqueue(start, 1900));
            session.tick(2100); // Poll timeout followed by a successful retry.
            fixture.receive(0x62, {0x03}, 2150);
            session.tick(2400);
            CHECK(writes.back()[1] == 0x42);
        } else if (scenario == Expired) {
            CHECK(session.enqueue(start, 350));
            CHECK(session.enqueue(fan, 1800));
            session.tick(1850); // Late UART scheduling cannot refresh the start.
            CHECK(writes.back()[1] == 0x41 && writes.back()[6] == 8);
        } else if (scenario == RemoteStop) {
            fixture.receive(0x62, {0x02, 0, 0, 1, 3}, 400);
            CHECK(session.enqueue(start, 450)); // Change mode while running.
            fixture.receive(0x62, {0x02, 0, 0, 0, 3}, 500);
            session.tick(600);
            CHECK(writes.back()[1] == 0x42);
        } else if (scenario == Duplicate) {
            CHECK(session.enqueue(start, 350));
            session.tick(600);
            CHECK(writes.back()[8] == 1);
            CHECK(!session.enqueue(start, 610));
            fixture.receive(0x61, {}, 650);
            CHECK(!session.enqueue(start, 700));
            session.tick(900);
            CHECK(writes.back()[1] == 0x42);
            fixture.receive(0x62, {0x02, 0, 0, 0, 1}, 950);
            CHECK(session.enqueue(start, 1000));
            session.tick(1200);
            CHECK(writes.back()[1] == 0x41 && writes.back()[8] == 1);
        } else if (scenario == ChangeMode) {
            fixture.receive(0x62, {0x02, 0, 0, 1, 3}, 400);
            CHECK(session.enqueue(start, 450));
            session.tick(600);
            CHECK(writes.back()[1] == 0x41 && writes.back()[6] == 2);
        } else {
            CHECK(session.enqueue(start, 350));
            fixture.receive(0x62, {0x02, 0, 0, 1, 3}, 400);
            fixture.receive(0x62, {0x02, 0, 0, 0, 3}, 500);
            session.tick(600);
            CHECK(writes.back()[1] == 0x42);
        }
    }
}

void test_ota_health() {
    app::recovery::HealthWindow health;
    for (int i = 0; i < 30; ++i) CHECK(!health.observe(i * 1000000, i, true));
    CHECK(!health.observe(30000000, 29, true));  // Duplicate frame
    CHECK(health.observe(31000000, 30, true));
    CHECK(!health.observe(32000000, 31, false)); // Lost fabric, Wi-Fi or CN105
    CHECK(!health.observe(33000000, 32, true));
    CHECK(!health.observe(64000000, 33, true)); // Stale reports cannot prove a healthy boot
    for (int i = 1; i < 30; ++i) CHECK(!health.observe(64000000 + i * 1000000, 33 + i, true));
    CHECK(health.observe(94000000, 63, true));
}
}  // namespace

int main() {
    test_start_intent();
    test_ota_health();
    test_protocol();
    test_parser_and_decoding();
    test_unknown_values_do_not_overwrite();
    test_session();
    test_energy();
    test_power_on_is_not_retried();
    test_queued_start_is_discarded_on_disconnect();
    if (failures) {
        std::cerr << failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All CN105 tests passed\n";
    return EXIT_SUCCESS;
}

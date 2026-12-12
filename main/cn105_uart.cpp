#include "cn105_uart.hpp"

#include "cn105/session.hpp"

#include <driver/uart.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <sdkconfig.h>

#if CONFIG_CN105_STATUS_WEB
#include "status_web.hpp"
#endif

#include <atomic>
#include <memory>
#include <utility>

namespace app {
namespace {
constexpr const char *kTag = "cn105_uart";
constexpr size_t kRxBufferSize = 256;

struct ControlMessage {
    uint64_t requested_ms;
    uint32_t connection_epoch;
    uint8_t fields;
    uint8_t power;
    uint8_t mode;
    uint8_t fan;
    uint8_t vane;
    float temperature;
};

QueueHandle_t command_queue;
// Odd epochs accept commands. A message from an earlier connection is discarded.
std::atomic<uint32_t> connection_epoch{0};
std::unique_ptr<cn105::Session> session;
StateCallback state_callback;

uint64_t now_ms() {
    return static_cast<uint64_t>(esp_timer_get_time() / 1000);
}

void write_uart(const uint8_t *data, size_t size) {
    const int written = uart_write_bytes(static_cast<uart_port_t>(CONFIG_CN105_UART_PORT), data, size);
    if (written != static_cast<int>(size)) ESP_LOGE(kTag, "Short UART write: %d/%u", written, size);
}

void uart_task(void *) {
    session = std::make_unique<cn105::Session>(write_uart, [](const cn105::State &state) {
        const auto epoch = connection_epoch.load();
        if (static_cast<bool>(epoch & 1) != state.connected) connection_epoch.store(epoch + 1);
        if (state_callback) state_callback(state);
    });
    session->start(now_ms());
#if CONFIG_CN105_STATUS_WEB
    uint64_t next_snapshot_ms = 0;
#endif

    uint8_t bytes[64];
    while (true) {
        ControlMessage message{};
        while (xQueueReceive(command_queue, &message, 0) == pdTRUE) {
            if (message.connection_epoch != connection_epoch.load()) continue;
            cn105::ControlRequest request;
            if (message.fields & 0x01) request.power = static_cast<cn105::Power>(message.power);
            if (message.fields & 0x02) request.mode = static_cast<cn105::Mode>(message.mode);
            if (message.fields & 0x04) request.target_temperature_c = message.temperature;
            if (message.fields & 0x08) request.fan = static_cast<cn105::Fan>(message.fan);
            if (message.fields & 0x10) request.vane = static_cast<cn105::Vane>(message.vane);
            session->enqueue(request, message.requested_ms);
        }
        const int count = uart_read_bytes(static_cast<uart_port_t>(CONFIG_CN105_UART_PORT), bytes, sizeof(bytes),
                                          pdMS_TO_TICKS(20));
        const uint64_t timestamp = now_ms();
        for (int i = 0; i < count; ++i) session->feed(bytes[i], timestamp);
        session->tick(timestamp);
#if CONFIG_CN105_STATUS_WEB
        if (timestamp >= next_snapshot_ms) {
            status_web_publish(session->state());
            next_snapshot_ms = timestamp + 1000;
        }
#endif
    }
}
}  // namespace

bool cn105_uart_start(StateCallback callback) {
    state_callback = std::move(callback);
    command_queue = xQueueCreate(8, sizeof(ControlMessage));
    if (!command_queue) return false;

    const uart_config_t config{
        .baud_rate = CONFIG_CN105_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_EVEN,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .rx_flow_ctrl_thresh = 0,
        .source_clk = UART_SCLK_DEFAULT,
        .flags = {},
    };
    const auto port = static_cast<uart_port_t>(CONFIG_CN105_UART_PORT);
    if (uart_driver_install(port, kRxBufferSize, 0, 0, nullptr, 0) != ESP_OK ||
        uart_param_config(port, &config) != ESP_OK ||
        uart_set_pin(port, CONFIG_CN105_UART_TX_PIN, CONFIG_CN105_UART_RX_PIN,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGE(kTag, "Failed to configure UART%d", CONFIG_CN105_UART_PORT);
        return false;
    }
    ESP_LOGI(kTag, "CN105 UART%d: RX=%d TX=%d %d 8E1", CONFIG_CN105_UART_PORT,
             CONFIG_CN105_UART_RX_PIN, CONFIG_CN105_UART_TX_PIN, CONFIG_CN105_UART_BAUD);
    return xTaskCreate(uart_task, "cn105", 6144, nullptr, 5, nullptr) == pdPASS;
}

bool cn105_enqueue(const cn105::ControlRequest &request) {
    const auto epoch = connection_epoch.load();
    if (!(epoch & 1) || request.empty()) return false;
    ControlMessage message{};
    message.requested_ms = now_ms();
    message.connection_epoch = epoch;
    if (request.power) { message.fields |= 0x01; message.power = static_cast<uint8_t>(*request.power); }
    if (request.mode) { message.fields |= 0x02; message.mode = static_cast<uint8_t>(*request.mode); }
    if (request.target_temperature_c) { message.fields |= 0x04; message.temperature = *request.target_temperature_c; }
    if (request.fan) { message.fields |= 0x08; message.fan = static_cast<uint8_t>(*request.fan); }
    if (request.vane) { message.fields |= 0x10; message.vane = static_cast<uint8_t>(*request.vane); }
    return xQueueSend(command_queue, &message, 0) == pdTRUE;
}

}  // namespace app

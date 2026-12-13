#include "app_matter.hpp"

#include "cn105_uart.hpp"
#include "device_name.hpp"

#include <app/clusters/fan-control-server/CodegenIntegration.h>
#include <app/server/CommissioningWindowManager.h>
#include <app/server/Server.h>
#include <esp_log.h>
#include <esp_matter_console.h>
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#include "ota_recovery.hpp"
#include "ota_health.hpp"
#include <esp_timer.h>
#include <esp_netif.h>
#endif
#include <platform/CHIPDeviceLayer.h>
#include <setup_payload/OnboardingCodesUtil.h>
#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include <platform/ESP32/OpenthreadLauncher.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>

using namespace chip::app::Clusters;
using namespace esp_matter;

namespace app {
namespace {
constexpr const char *kTag = "matter_cn105";
constexpr uint32_t kCustomClusterId = 0xFFF1FC00;
constexpr uint32_t kConnectedAttr = 0x0000;
constexpr uint32_t kCompressorAttr = 0x0001;
constexpr uint32_t kPowerAttr = 0x0002;
constexpr uint32_t kEnergyAttr = 0x0003;
constexpr uint32_t kRuntimeAttr = 0x0004;
constexpr uint32_t kOutsideTempAttr = 0x0005;
constexpr uint32_t kErrorAttr = 0x0006;
constexpr uint32_t kFanCodeAttr = 0x0007;
constexpr uint32_t kVaneCodeAttr = 0x0008;

uint16_t thermostat_endpoint_id = 0;
uint16_t fan_endpoint_id = 0;
std::atomic<bool> publishing{false};

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
// Sample current network and protocol health on fresh CN105 reports.
void check_boot_health(const cn105::State &state) {
    if (!recovery::pending()) return;
    static recovery::HealthWindow window;
    esp_netif_ip_info_t ip{};
    auto *wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    bool network_ready = wifi && esp_netif_is_netif_up(wifi) &&
        esp_netif_get_ip_info(wifi, &ip) == ESP_OK && ip.ip.addr;
#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
    network_ready = network_ready || chip::DeviceLayer::ConnectivityMgr().IsThreadAttached();
#endif
    const bool healthy = state.connected && state.power && state.mode && network_ready &&
        chip::Server::GetInstance().GetFabricTable().FabricCount() > 0;
    if (window.observe(esp_timer_get_time(), state.valid_frames, healthy)) recovery::confirm();
}
#endif

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#define CN105_OT_RADIO_CONFIG() { .radio_mode = RADIO_MODE_NATIVE }
#define CN105_OT_HOST_CONFIG() { .host_connection_mode = HOST_CONNECTION_MODE_NONE }
#define CN105_OT_PORT_CONFIG() { .storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10 }
#endif

std::optional<cn105::Mode> mode_from_matter(uint8_t value) {
    switch (value) {
    case 1: return cn105::Mode::Auto;
    case 3: return cn105::Mode::Cool;
    case 4: return cn105::Mode::Heat;
    case 7: return cn105::Mode::Fan;
    case 8: return cn105::Mode::Dry;
    default: return std::nullopt;
    }
}

uint8_t mode_to_matter(cn105::Mode mode) {
    switch (mode) {
    case cn105::Mode::Auto: return 1;
    case cn105::Mode::Cool: return 3;
    case cn105::Mode::Heat: return 4;
    case cn105::Mode::Fan: return 7;
    case cn105::Mode::Dry: return 8;
    }
    return 0;
}

std::optional<cn105::Fan> fan_from_matter(uint8_t value) {
    switch (value) {
    case 1: return cn105::Fan::Speed1;
    case 2: return cn105::Fan::Speed2;
    case 3: return cn105::Fan::Speed4;
    case 4: return cn105::Fan::Speed3;
    case 5: return cn105::Fan::Auto;
    default: return std::nullopt;
    }
}

uint8_t fan_to_matter(cn105::Fan fan) {
    switch (fan) {
    case cn105::Fan::Auto: return 5;
    case cn105::Fan::Quiet:
    case cn105::Fan::Speed1: return 1;
    case cn105::Fan::Speed2: return 2;
    case cn105::Fan::Speed3: return 3;
    case cn105::Fan::Speed4: return 3;
    }
    return 0;
}

void update_attribute(uint32_t cluster_id, uint32_t attribute_id, esp_matter_attr_val_t value) {
    const uint16_t endpoint_id = cluster_id == FanControl::Id ? fan_endpoint_id : thermostat_endpoint_id;
    if (endpoint_id) attribute::update(endpoint_id, cluster_id, attribute_id, &value);
}

esp_err_t attribute_update(attribute::callback_type_t type, uint16_t endpoint_id, uint32_t cluster_id,
                           uint32_t attribute_id, esp_matter_attr_val_t *value, void *) {
    if (type != attribute::PRE_UPDATE || publishing ||
        !thermostat_endpoint_id || !fan_endpoint_id ||
        endpoint_id != (cluster_id == FanControl::Id ? fan_endpoint_id : thermostat_endpoint_id))
        return ESP_OK;

    cn105::ControlRequest request;
    if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
        request.power = value->val.b ? cn105::Power::On : cn105::Power::Off;
    } else if (cluster_id == FanControl::Id && attribute_id == FanControl::Attributes::PercentSetting::Id) {
        if (value->is_null()) return ESP_OK;
        const auto percent = value->val.u8;
        if (percent > 100) return ESP_ERR_INVALID_ARG;
        if (percent == 0) request.power = cn105::Power::Off;
        else if (percent <= 25) request.fan = cn105::Fan::Speed1;
        else if (percent <= 50) request.fan = cn105::Fan::Speed2;
        else if (percent <= 75) request.fan = cn105::Fan::Speed3;
        else request.fan = cn105::Fan::Speed4;
    } else if (cluster_id == FanControl::Id && attribute_id == FanControl::Attributes::FanMode::Id) {
        if (value->val.u8 == 0) request.power = cn105::Power::Off;
        else {
            const auto fan = fan_from_matter(value->val.u8);
            if (!fan) return ESP_ERR_INVALID_ARG;
            // A fan-speed write can arrive while the grouped thermostat is off.
            request.fan = *fan;
        }
    } else if (cluster_id != Thermostat::Id) {
        return ESP_OK;
    } else if (attribute_id == Thermostat::Attributes::SystemMode::Id) {
        if (value->val.u8 == 0) request.power = cn105::Power::Off;
        else {
            const auto mode = mode_from_matter(value->val.u8);
            if (!mode) return ESP_ERR_INVALID_ARG;
            request.power = cn105::Power::On;
            request.mode = *mode;
        }
    } else if (attribute_id == Thermostat::Attributes::OccupiedHeatingSetpoint::Id ||
               attribute_id == Thermostat::Attributes::OccupiedCoolingSetpoint::Id) {
        if (value->val.i16 < 1600 || value->val.i16 > 3100) return ESP_ERR_INVALID_ARG;
        request.target_temperature_c = value->val.i16 / 100.0f;
    } else {
        return ESP_OK;
    }
    return cn105_enqueue(request) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t identify(identification::callback_type_t, uint16_t, uint8_t, uint8_t, void *) {
    ESP_LOGI(kTag, "Identify requested");
    return ESP_OK;
}

void device_event(const ChipDeviceEvent *event, intptr_t) {
    if (event->Type == chip::DeviceLayer::DeviceEventType::kDnssdInitialized) {
        device_name_advertise();
    }
    if (event->Type == chip::DeviceLayer::DeviceEventType::kCHIPoBLEAdvertisingChange &&
        event->CHIPoBLEAdvertisingChange.Result == chip::DeviceLayer::kActivity_Started &&
        chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
#if CONFIG_THREAD_NETWORK_COMMISSIONING_DRIVER && CONFIG_WIFI_NETWORK_COMMISSIONING_DRIVER && !CHIP_PROGRESS_LOGGING
        // The size-optimized dual build omits CHIP progress logs, including the setup code.
        char buffer[chip::kManualSetupLongCodeCharLength + 2]; // Check digit and terminator.
        chip::MutableCharSpan code(buffer);
        if (GetManualPairingCode(code, chip::RendezvousInformationFlag::kBLE) == CHIP_NO_ERROR)
            ESP_LOGW(kTag, "Manual pairing code: [%s]", code.data());
#else
        PrintOnboardingCodes(chip::RendezvousInformationFlag::kBLE);
#endif
    }
    if (event->Type == chip::DeviceLayer::DeviceEventType::kCommissioningComplete)
        ESP_LOGI(kTag, "Matter commissioning complete");
    if (event->Type == chip::DeviceLayer::DeviceEventType::kFabricRemoved &&
        chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
        auto &manager = chip::Server::GetInstance().GetCommissioningWindowManager();
        if (!manager.IsCommissioningWindowOpen()) {
            const auto error = manager.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(300),
                                                                     chip::CommissioningWindowAdvertisement::kDnssdOnly);
            if (error != CHIP_NO_ERROR) ESP_LOGW(kTag, "Could not reopen the Matter commissioning window");
        }
    }
}

void publish_work(intptr_t context) {
    std::unique_ptr<cn105::State> state(reinterpret_cast<cn105::State *>(context));
    publishing = true;
    if (state->room_temperature_c) {
        const auto value = esp_matter_nullable_int16(static_cast<int16_t>(std::lround(*state->room_temperature_c * 100)));
        update_attribute(Thermostat::Id, Thermostat::Attributes::LocalTemperature::Id, value);
    }
    if (state->power) {
        update_attribute(OnOff::Id, OnOff::Attributes::OnOff::Id,
                         esp_matter_bool(*state->power == cn105::Power::On));
    }
    if (state->power && *state->power == cn105::Power::Off) {
        update_attribute(Thermostat::Id, Thermostat::Attributes::SystemMode::Id, esp_matter_enum8(0));
    } else if (state->mode) {
        update_attribute(Thermostat::Id, Thermostat::Attributes::SystemMode::Id,
                         esp_matter_enum8(mode_to_matter(*state->mode)));
    }
    if (state->target_temperature_c && state->mode) {
        const int16_t target = static_cast<int16_t>(std::lround(*state->target_temperature_c * 100));
        if (*state->mode == cn105::Mode::Heat) {
            update_attribute(Thermostat::Id, Thermostat::Attributes::OccupiedHeatingSetpoint::Id,
                             esp_matter_int16(target));
        } else if (*state->mode == cn105::Mode::Auto) {
            update_attribute(Thermostat::Id, Thermostat::Attributes::OccupiedHeatingSetpoint::Id,
                             esp_matter_int16(target - 125));
            update_attribute(Thermostat::Id, Thermostat::Attributes::OccupiedCoolingSetpoint::Id,
                             esp_matter_int16(target + 125));
        } else {
            update_attribute(Thermostat::Id, Thermostat::Attributes::OccupiedCoolingSetpoint::Id,
                             esp_matter_int16(target));
        }
    }
    if (state->fan) {
        const uint8_t fan_mode = state->power && *state->power == cn105::Power::Off ? 0 : fan_to_matter(*state->fan);
        update_attribute(FanControl::Id, FanControl::Attributes::FanMode::Id, esp_matter_enum8(fan_mode));
        using cn105::Fan;
        uint8_t percent = 0;
        if (fan_mode != 0) {
            switch (*state->fan) {
            case Fan::Quiet: percent = 10; break;
            case Fan::Speed1: percent = 25; break;
            case Fan::Speed2: percent = 50; break;
            case Fan::Speed3: percent = 75; break;
            case Fan::Speed4: percent = 100; break;
            case Fan::Auto: break;
            }
        }
        // PercentCurrent is read-only over Matter. Publish through the cluster's local setter.
        if (auto *fan = FanControl::FindClusterOnEndpoint(fan_endpoint_id)) fan->SetPercentCurrent(percent);
        const nullable<uint8_t> setting = fan_mode == 5 ? nullable<uint8_t>() : nullable<uint8_t>(percent);
        update_attribute(FanControl::Id, FanControl::Attributes::PercentSetting::Id,
                         esp_matter_nullable_uint8(setting));
        update_attribute(kCustomClusterId, kFanCodeAttr, esp_matter_nullable_uint8(static_cast<uint8_t>(*state->fan)));
    }
    if (state->operating && state->mode) {
        uint16_t running_state = 0;
        if (*state->operating) {
            if (*state->mode == cn105::Mode::Heat) running_state = 0x0001;
            else if (*state->mode == cn105::Mode::Cool) running_state = 0x0002;
            else running_state = 0x0004;
        }
        update_attribute(Thermostat::Id, Thermostat::Attributes::ThermostatRunningState::Id,
                         esp_matter_bitmap16(running_state));
    }
    if (state->vane)
        update_attribute(kCustomClusterId, kVaneCodeAttr, esp_matter_nullable_uint8(static_cast<uint8_t>(*state->vane)));

    energy::publish(thermostat_endpoint_id, *state);
    update_attribute(kCustomClusterId, kConnectedAttr, esp_matter_bool(state->connected));
    if (state->compressor_frequency_hz)
        update_attribute(kCustomClusterId, kCompressorAttr, esp_matter_nullable_uint16(*state->compressor_frequency_hz));
    update_attribute(kCustomClusterId, kPowerAttr,
                     state->connected && state->input_power_w ? esp_matter_nullable_uint32(*state->input_power_w)
                                                               : esp_matter_nullable_uint32(nullable<uint32_t>()));
    if (state->energy_wh)
        update_attribute(kCustomClusterId, kEnergyAttr, esp_matter_nullable_uint64(*state->energy_wh));
    if (state->runtime_minutes)
        update_attribute(kCustomClusterId, kRuntimeAttr, esp_matter_nullable_uint32(*state->runtime_minutes));
    if (state->outside_temperature_c)
        update_attribute(kCustomClusterId, kOutsideTempAttr,
                         esp_matter_nullable_int16(static_cast<int16_t>(std::lround(*state->outside_temperature_c * 100))));
    if (state->error_code)
        update_attribute(kCustomClusterId, kErrorAttr, esp_matter_nullable_uint16(*state->error_code));
    publishing = false;
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    check_boot_health(*state);
#endif
}
}  // namespace

esp_err_t matter_init() {
    node::config_t node_config;
    static_assert(kDeviceNameCapacity <= sizeof(node_config.root_node.basic_information.node_label));
    std::strcpy(node_config.root_node.basic_information.node_label, device_name());
    node_t *node = node::create(&node_config, attribute_update, identify);
    if (!node) return ESP_FAIL;

    endpoint::room_air_conditioner::config_t config;
    config.thermostat.local_temperature = nullable<int16_t>();
    config.thermostat.control_sequence_of_operation = 4;
    config.thermostat.system_mode = 0;
    config.thermostat.features.heating.occupied_heating_setpoint = 2000;
    config.thermostat.features.cooling.occupied_cooling_setpoint = 2400;
    config.thermostat.feature_flags = cluster::thermostat::feature::heating::get_id() |
                                      cluster::thermostat::feature::cooling::get_id() |
                                      cluster::thermostat::feature::auto_mode::get_id();
    endpoint_t *endpoint = endpoint::room_air_conditioner::create(node, &config, ENDPOINT_FLAG_NONE, nullptr);
    if (!endpoint) return ESP_FAIL;
    thermostat_endpoint_id = endpoint::get_id(endpoint);
    if (energy::add(endpoint) != ESP_OK) return ESP_FAIL;

    cluster_t *thermostat = cluster::get(endpoint, Thermostat::Id);
    cluster::thermostat::attribute::create_thermostat_running_state(thermostat, 0);

    endpoint::fan::config_t fan_config;
    fan_config.fan_control.fan_mode_sequence = 2; // Off, Low, Medium, High, Auto.
    endpoint_t *fan = endpoint::fan::create(node, &fan_config, ENDPOINT_FLAG_NONE, nullptr);
    if (!fan || endpoint::set_parent_endpoint(fan, endpoint) != ESP_OK) return ESP_FAIL;
    fan_endpoint_id = endpoint::get_id(fan);

#if CONFIG_WIFI_NETWORK_COMMISSIONING_DRIVER && CONFIG_THREAD_NETWORK_COMMISSIONING_DRIVER
    // The SDK defaults both feature maps to Wi-Fi. Preserve the HVAC endpoint IDs.
    static_assert(CONFIG_WIFI_NETWORK_ENDPOINT_ID == 0 && CONFIG_THREAD_NETWORK_ENDPOINT_ID == 3);
    endpoint::secondary_network_interface::config_t thread_interface;
    thread_interface.network_commissioning.feature_map =
        chip::to_underlying(NetworkCommissioning::Feature::kThreadNetworkInterface);
    auto *thread = endpoint::secondary_network_interface::create(node, &thread_interface, ENDPOINT_FLAG_NONE, nullptr);
    if (!thread || endpoint::get_id(thread) != CONFIG_THREAD_NETWORK_ENDPOINT_ID ||
        !cluster::get(thread, NetworkCommissioning::Id)) return ESP_FAIL;
#endif

    cluster_t *custom = cluster::create(endpoint, kCustomClusterId, CLUSTER_FLAG_SERVER);
    if (!custom) return ESP_FAIL;
    cluster::global::attribute::create_feature_map(custom, 0);
    cluster::global::attribute::create_cluster_revision(custom, 1);
    attribute::create(custom, kConnectedAttr, ATTRIBUTE_FLAG_NONE, esp_matter_bool(false));
    attribute::create(custom, kCompressorAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint16(nullable<uint16_t>()));
    attribute::create(custom, kPowerAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint32(nullable<uint32_t>()));
    attribute::create(custom, kEnergyAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint64(nullable<uint64_t>()));
    attribute::create(custom, kRuntimeAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint32(nullable<uint32_t>()));
    attribute::create(custom, kOutsideTempAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_int16(nullable<int16_t>()));
    attribute::create(custom, kErrorAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint16(nullable<uint16_t>()));
    attribute::create(custom, kFanCodeAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint8(nullable<uint8_t>()));
    attribute::create(custom, kVaneCodeAttr, ATTRIBUTE_FLAG_NULLABLE, esp_matter_nullable_uint8(nullable<uint8_t>()));

    ESP_LOGI(kTag, "Matter Room Air Conditioner endpoint %u with child Fan endpoint %u",
             thermostat_endpoint_id, fan_endpoint_id);
#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
    esp_openthread_platform_config_t thread_config = {
        .radio_config = CN105_OT_RADIO_CONFIG(),
        .host_config = CN105_OT_HOST_CONFIG(),
        .port_config = CN105_OT_PORT_CONFIG(),
    };
    set_openthread_platform_config(&thread_config);
#endif
    const esp_err_t error = esp_matter::start(device_event);
    if (error == ESP_OK) {
        const auto label_result = chip::DeviceLayer::PlatformMgr().ScheduleWork([](intptr_t) {
            energy::initialize_accuracy(thermostat_endpoint_id);
            char label[kDeviceNameCapacity];
            std::strcpy(label, device_name());
            auto value = esp_matter_char_str(label, std::strlen(label));
            const auto result = attribute::update(0, BasicInformation::Id, BasicInformation::Attributes::NodeLabel::Id,
                                                  &value);
            if (result != ESP_OK) ESP_LOGW(kTag, "Could not synchronize the Matter node label: %s", esp_err_to_name(result));
        });
        if (label_result != CHIP_NO_ERROR) ESP_LOGW(kTag, "Could not schedule Matter node label synchronization");
    }
#if CONFIG_ENABLE_CHIP_SHELL
    if (error == ESP_OK) {
        esp_matter::console::diagnostics_register_commands();
        esp_matter::console::wifi_register_commands();
        esp_matter::console::init();
    }
#endif
    return error;
}

void matter_publish(const cn105::State &state) {
    auto *copy = new (std::nothrow) cn105::State(state);
    if (!copy) return;
    if (chip::DeviceLayer::PlatformMgr().ScheduleWork(publish_work, reinterpret_cast<intptr_t>(copy)) != CHIP_NO_ERROR) {
        delete copy;
        ESP_LOGW(kTag, "Could not schedule the CN105 state update");
    }
}

}  // namespace app

#include "app_matter.hpp"
#include "energy.hpp"

#include <app/clusters/electrical-energy-measurement-server/CodegenIntegration.h>
#include <app/clusters/electrical-power-measurement-server/ElectricalPowerMeasurementDelegate.h>
#include <app/reporting/reporting.h>
#include <esp_log.h>

namespace app::energy {
namespace {
namespace Power = chip::app::Clusters::ElectricalPowerMeasurement;
namespace Energy = chip::app::Clusters::ElectricalEnergyMeasurement;
using Reading = chip::app::DataModel::Nullable<int64_t>;
using Accuracy = Power::Structs::MeasurementAccuracyStruct::Type;
using Range = Power::Structs::MeasurementAccuracyRangeStruct::Type;

Accuracy accuracy(Power::MeasurementTypeEnum type, Range &range, int64_t maximum) {
    // The unit supplies these estimates. No calibrated error bound is available.
    // Use the full representable span rather than claiming sensor precision.
    range.rangeMax = maximum;
    range.fixedMax.SetValue(static_cast<uint64_t>(maximum));
    Accuracy value{};
    value.measurementType = type;
    value.measured = false;
    value.maxMeasuredValue = maximum;
    value.accuracyRanges = {&range, 1};
    return value;
}

class PowerDelegate final : public Power::Delegate {
public:
    std::optional<int64_t> active;
    Power::PowerModeEnum GetPowerMode() override { return Power::PowerModeEnum::kAc; }
    uint8_t GetNumberOfMeasurementTypes() override { return 1; }
    Reading GetActivePower() override { return active ? Reading(*active) : Reading(); }

    CHIP_ERROR StartAccuracyRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetAccuracyByIndex(uint8_t index, Accuracy &out) override {
        if (index) return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
        out = accuracy(Power::MeasurementTypeEnum::kActivePower, range_, kMaxPowerMw);
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR EndAccuracyRead() override { return CHIP_NO_ERROR; }

    // The SDK requires the delegate methods even for unadvertised optional attributes.
    CHIP_ERROR StartRangesRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetRangeByIndex(uint8_t, Power::Structs::MeasurementRangeStruct::Type &) override {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndRangesRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR StartHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetHarmonicCurrentsByIndex(uint8_t, Power::Structs::HarmonicMeasurementStruct::Type &) override {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR StartHarmonicPhasesRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetHarmonicPhasesByIndex(uint8_t, Power::Structs::HarmonicMeasurementStruct::Type &) override {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndHarmonicPhasesRead() override { return CHIP_NO_ERROR; }
    Reading GetVoltage() override { return {}; }
    Reading GetActiveCurrent() override { return {}; }
    Reading GetReactiveCurrent() override { return {}; }
    Reading GetApparentCurrent() override { return {}; }
    Reading GetReactivePower() override { return {}; }
    Reading GetApparentPower() override { return {}; }
    Reading GetRMSVoltage() override { return {}; }
    Reading GetRMSCurrent() override { return {}; }
    Reading GetRMSPower() override { return {}; }
    Reading GetFrequency() override { return {}; }
    Reading GetPowerFactor() override { return {}; }
    Reading GetNeutralCurrent() override { return {}; }
private:
    Range range_{};
};

PowerDelegate power;
bool accuracy_ready = false;
std::optional<int64_t> last_energy;
} // namespace

esp_err_t add(esp_matter::endpoint_t *endpoint) {
    using namespace esp_matter;
    endpoint::electrical_sensor::config_t sensor;
    sensor.power_topology.feature_flags = cluster::power_topology::feature::node_topology::get_id();
    auto &epm = sensor.with_electrical_power_measurement();
    epm.delegate = &power;
    epm.feature_flags = cluster::electrical_power_measurement::feature::alternating_current::get_id();
    namespace features = cluster::electrical_energy_measurement::feature;
    sensor.with_electrical_energy_measurement().feature_flags =
        features::imported_energy::get_id() | features::cumulative_energy::get_id();
    if (endpoint::electrical_sensor::add(endpoint, &sensor) != ESP_OK ||
        !cluster::get(endpoint, Power::Id) || !cluster::get(endpoint, Energy::Id) ||
        !cluster::get(endpoint, chip::app::Clusters::PowerTopology::Id)) return ESP_FAIL;
    return ESP_OK;
}

void initialize_accuracy(uint16_t id) {
    Range range{};
    accuracy_ready = Energy::SetMeasurementAccuracy(id, accuracy(Power::MeasurementTypeEnum::kElectricalEnergy,
                                                               range, kMaxEnergyMwh)) == CHIP_NO_ERROR;
    if (!accuracy_ready) ESP_LOGE("cn105_energy", "Energy cluster unavailable");
}

// Both this callback and attribute reads execute on the Matter thread.
void publish(uint16_t id, const cn105::State &state) {
    auto next = active_power_mw(state);
    if (next != power.active) {
        power.active = next;
        MatterReportingAttributeChangeCallback(id, Power::Id, Power::Attributes::ActivePower::Id);
    }
    const auto total = imported_energy_mwh(state);
    if (!total || total == last_energy) return;
    if (!accuracy_ready) initialize_accuracy(id);
    if (!accuracy_ready) return;
    Energy::Structs::EnergyMeasurementStruct::Type sample{};
    sample.energy = *total;
    if (Energy::NotifyCumulativeEnergyMeasured(id, chip::app::DataModel::MakeNullable(sample),
                                              chip::app::DataModel::NullNullable)) last_energy = total;
}
} // namespace app::energy

#pragma once

#include "ota_pq_manifest.hpp"

#include <esp_partition.h>

namespace app::ota_pq {
bool read_digest(const esp_partition_t *partition, size_t image_size, Digest &digest);
}

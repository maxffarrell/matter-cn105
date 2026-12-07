#pragma once

#define MLD_CONFIG_PARAMETER_SET 87
#define MLD_CONFIG_NAMESPACE_PREFIX cn105_mldsa87
#define MLD_CONFIG_NO_KEYPAIR_API
#define MLD_CONFIG_NO_SIGN_API
#define MLD_CONFIG_REDUCE_RAM
#define MLD_CONFIG_CUSTOM_ALLOC_FREE
#include <stdlib.h>
#define MLD_CUSTOM_ALLOC(v, T, N) T *v = (T *)aligned_alloc(MLD_DEFAULT_ALIGN, MLD_ALIGN_UP(sizeof(T) * (N)))
#define MLD_CUSTOM_FREE(v, T, N) free(v)

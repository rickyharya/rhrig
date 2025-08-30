// verusscan.h
#pragma once
#include "miner_data.h"   // supaya struct header dikenal

bool scanhash_verus(int thr_id,
                    const miner_data::header &h,
                    int max_id,
                    uint8_t *hash_nonce);

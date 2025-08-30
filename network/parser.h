#pragma once
#include <string>
#include <variant>
#include <simdjson.h>
#include <array>
#include <cstdint>
#include <cstring> // for memcpy
#include <memory>  // for unique_ptr
#include "miner_data.h"

/* ---------- Parser Stratum (SIMDJSON ondemand) -------- */
class Parser {
public:
    enum class Control { AuthRequired, Subscribed, Accepted, Ignore };

    std::variant<miner_data::stratum_data, Control> parse(const std::string& json_line);

private:
    simdjson::ondemand::parser simd_;
    bool authorized_ = false;
    std::string current_target_;
    uint32_t current_target_le_[8];
    uint8_t target_be[32];
    std::string            current_target_hex_;
    std::string            xnonce;

};
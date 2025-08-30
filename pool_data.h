#pragma once
#include <asio.hpp>
#include <thread>
#include <atomic>
#include <string>
#include <vector>
#include <simdjson.h>
#include "miner_data.h"

/**
 * PoolData: Stratum TCP client (non-TLS) di background thread.
 * - Connect ke pool
 * - Kirim subscribe + authorize
 * - Terima pesan, parse (simdjson)
 * - Isi miner_data::stratum_data via set_header()
 * - Update target via set_target()
 * - Tangkap xnonce1 dari:
 *    * hasil authorize: result berupa array, ambil elemen ke-2
 *    * method mining.set_extranonce
 */
class PoolData {
public:
    PoolData(std::string host,
             std::string port,
             std::string user,
             std::string pass,
             miner_data& mdata);

    ~PoolData();

    void start();  // jalankan io_context di thread terpisah
    void stop();   // hentikan dan join thread

    void send_raw(const std::string& json);
    void submit(const std::string& solution, const std::string& nonce, const std::string& id, const std::string& time);

private:
    // koneksi & io
    void do_connect_();
    void send_subscribe_();
    void send_authorize_();
    void read_loop_();
    void handle_line_(const std::string& line);

    // handler untuk method & result
    void handle_method_notify_(simdjson::simdjson_result<simdjson::ondemand::document>& doc);
    void handle_method_set_target_(simdjson::simdjson_result<simdjson::ondemand::document>& doc);
    void handle_method_set_difficulty_(simdjson::simdjson_result<simdjson::ondemand::document>& doc);
    void handle_method_set_extranonce_(simdjson::simdjson_result<simdjson::ondemand::document>& doc);
    void handle_result_by_id_(simdjson::simdjson_result<simdjson::ondemand::document>& doc);

    void write_json_(const std::string& s);

    // helper
    static bool hex_to_bytes_(const std::string& hex, std::vector<uint8_t>& out);

private:
    // config
    std::string host_, port_, user_, pass_;

    // tujuan penyimpanan
    miner_data& mdata_;

    // asio
    asio::io_context io_;
    asio::ip::tcp::resolver resolver_{io_};
    asio::ip::tcp::socket   socket_{io_};
    asio::executor_work_guard<asio::io_context::executor_type> work_guard_{asio::make_work_guard(io_)};

    std::thread worker_;
    std::atomic<bool> running_{false};

    asio::streambuf rbuf_;
    simdjson::ondemand::parser parser_;

    int next_id_ = 1;
};

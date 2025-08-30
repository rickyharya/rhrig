#include "pool_data.h"
#include <iostream>

using simdjson::ondemand::json_type;

// ===== ctor/dtor =====
PoolData::PoolData(std::string host,
                   std::string port,
                   std::string user,
                   std::string pass,
                   miner_data& mdata)
    : host_(std::move(host)),
      port_(std::move(port)),
      user_(std::move(user)),
      pass_(std::move(pass)),
      mdata_(mdata) {}

PoolData::~PoolData() { stop(); }

// ===== public =====
void PoolData::start() {
    if (running_.exchange(true)) return;
    worker_ = std::thread([this]() {
        do_connect_();
        io_.run();
    });
}

void PoolData::stop() {
    if (!running_.exchange(false)) return;
    asio::post(io_, [this]() {
        if (socket_.is_open()) {
            asio::error_code ignored;
            socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
            socket_.close(ignored);
        }
    });
    work_guard_.reset();
    if (worker_.joinable()) worker_.join();
}

void PoolData::send_raw(const std::string& json) { write_json_(json); }

void PoolData::submit(const std::string &solution, const std::string &nonce, const std::string &id, const std::string &time)
{
    miner_data::stratum_data s;
    std::string extraNonce2_dummy(56, '0');
    uint8_t solution_full[1347] = { 0 };
    char solhex[2698];//asli [2695]
    unsigned char block_41970[3] = { 0xfd, 0x40, 0x05};
    std::vector<uint8_t> sol_byt;
    std::vector<uint8_t> nonce_byt;
    hex_to_bytes_(solution, sol_byt);
    hex_to_bytes_(nonce,nonce_byt);

    memcpy(solution_full,block_41970,3);
    memcpy(solution_full + 3, sol_byt.data(), 311);
    memcpy(solution_full + 1332, nonce_byt.data(), 15);

    for (int i = 0; i < 1347; i++) {//asli 1347
        snprintf(solhex + (i * 2), 3, "%02x", solution_full[i]);
    }
    solhex[2695] = '\0'; // Null-terminator di akhir


    std::string msg = R"({"id":999,"method":"mining.submit","params":[")" + user_ + R"(",")" +
    id.c_str() + R"(",")" + time.c_str() + R"(",")" + extraNonce2_dummy.c_str() + R"(",")" + solhex + R"("]})" "\n";

    write_json_(msg);
    std::cout<<"[stratum] submit = "<<msg<<"\n";
}

// ===== private =====
void PoolData::do_connect_() {
    resolver_.async_resolve(host_, port_,
        [this](std::error_code ec, asio::ip::tcp::resolver::results_type res) {
            if (ec) {
                std::cerr << "[stratum] resolve: " << ec.message() << "\n";
                return;
            }
            asio::async_connect(socket_, res,
                [this](std::error_code ec2, const asio::ip::tcp::endpoint&) {
                    if (ec2) {
                        std::cerr << "[stratum] connect: " << ec2.message() << "\n";
                        return;
                    }
                    std::cout << "[stratum] connected " << host_ << ":" << port_ << "\n";
                    send_subscribe_();
                    read_loop_();
                });
        });
}

void PoolData::send_subscribe_() {
    write_json_(R"({"id":1,"method":"mining.subscribe","params":[]})");
}

void PoolData::send_authorize_() {
    std::string auth = std::string("{\"id\":2,\"method\":\"mining.authorize\",\"params\":[\"")
                       + user_ + "\",\"" + pass_ + "\"]}";
    write_json_(auth);
}

void PoolData::read_loop_() {
    asio::async_read_until(socket_, rbuf_, '\n',
        [this](std::error_code ec, std::size_t) {
            if (ec) {
                if (running_.load()) std::cerr << "[stratum] read: " << ec.message() << "\n";
                return;
            }
            std::istream is(&rbuf_);
            std::string line;
            std::getline(is, line);
            if (!line.empty()) handle_line_(line);
            if (running_.load()) read_loop_();
        });
}

void PoolData::handle_line_(const std::string& line) {
    try {
        auto padded = simdjson::padded_string(line);
        auto doc_res = parser_.iterate(padded); // simdjson_result<ondemand::document>
        if (doc_res.error()) {
            std::cerr << "[stratum] JSON parse error: " << " | line=" << line << "\n";
            return;
        }

        // response (punya "id")
        if (doc_res.value()["method"].error() != simdjson::SUCCESS) {
            handle_result_by_id_(doc_res);
            return;
        }

        // notification (punya "method")
        if (doc_res.value()["method"].error() == simdjson::SUCCESS) {
            std::string_view method = doc_res.value()["method"].get_string().value();
            if (method == "mining.notify") {
                handle_method_notify_(doc_res);
            } else if (method == "mining.set_target") {
                handle_method_set_target_(doc_res);
            } else if (method == "mining.set_difficulty") {
                handle_method_set_difficulty_(doc_res);
            } else if (method == "mining.set_extranonce") {
                handle_method_set_extranonce_(doc_res);
            } else {
                std::cout << "[stratum] unknown method: " << method << "\n";
            }
            return;
        }

        // fallback debug
        std::cout << "[stratum] raw: " << line << "\n";

    } catch (const std::exception& e) {
        std::cerr << "[stratum] json err: " << e.what() << " | line=" << line << "\n";
    }
}

// ----- mining.notify -----
void PoolData::handle_method_notify_(simdjson::simdjson_result<simdjson::ondemand::document>& doc) {
    auto params_res = doc.value()["params"].get_array();
    if (params_res.error()) {
        std::cerr << "[stratum] notify: params array missing\n";
        return;
    }
    auto arr = params_res.value();

    miner_data::stratum_data j;

    auto it  = arr.begin();
    auto end = arr.end();

    auto take_string = [&](std::string& out) -> bool {
        if (it == end) return false;
        auto sres = (*it).get_string();
        if (sres.error()) return false;
        std::string_view sv = sres.value();
        out.assign(sv.begin(), sv.end());
        ++it;
        return true;
    };
    auto take_bool = [&](bool& out) -> bool {
        if (it == end) return false;
        auto bres = (*it).get_bool();
        if (bres.error()) return false;
        out = bres.value();
        ++it;
        return true;
    };

    // urutan: job_id, version, prevhash, markelroot, reverse, ntime, nbits, clean, solution
    take_string(j.job_id);
    take_string(j.version);
    take_string(j.prevhash);
    take_string(j.markelroot);
    take_string(j.reverse);
    take_string(j.ntime);
    take_string(j.nbits);
    take_bool(j.clean);
    take_string(j.solution);

    // ambil header lama
    auto old = mdata_.get_stratum_copy();

    miner_data::stratum_data updated = old;

    // job_id selalu diganti
    updated.job_id = j.job_id;

    if (j.clean) {
        // kalau clean, ganti semua field
        updated.version    = j.version;
        updated.prevhash   = j.prevhash;
        updated.markelroot = j.markelroot;
        updated.reverse    = j.reverse;
        updated.ntime      = j.ntime;
        updated.nbits      = j.nbits;
        updated.solution   = j.solution;
        mdata_.set_header(updated);
    } else {
        updated.job_id = j.job_id;
        // kalau tidak clean, tetap gunakan yang lama
        // tapi ntime bisa berubah (beberapa pool update ntime meski clean=false)
        // updated.ntime = j.ntime;
    }

    // set header baru
    

    std::cout << "[stratum] notify: job=" << j.job_id
              << " clean=" << (j.clean ? "true" : "false") << "\n";
}


// ----- mining.set_target -----
void PoolData::handle_method_set_target_(simdjson::simdjson_result<simdjson::ondemand::document>& doc) {
    auto params_res = doc.value()["params"].get_array();
    if (params_res.error()) {
        std::cerr << "[stratum] set_target: params missing\n";
        return;
    }
    auto arr = params_res.value();
    auto it = arr.begin();
    if (it == arr.end()) {
        std::cerr << "[stratum] set_target: empty params\n";
        return;
    }

    auto sres = (*it).get_string();
    if (sres.error()) {
        std::cerr << "[stratum] set_target: not a string\n";
        return;
    }
    std::string target_hex(sres.value());

    std::vector<uint8_t> tgt;
    if (!target_hex.empty() && hex_to_bytes_(target_hex, tgt) && tgt.size() == 32) {
        (void)mdata_.set_target(tgt.data(), tgt.size());
        std::cout << "[stratum] set_target len=" << tgt.size() << "\n";
    } else {
        std::cerr << "[stratum] set_target invalid hex/size\n";
    }
}

// ----- mining.set_difficulty -----
void PoolData::handle_method_set_difficulty_(simdjson::simdjson_result<simdjson::ondemand::document>& doc) {
    auto params_res = doc.value()["params"].get_array();
    if (params_res.error()) {
        std::cerr << "[stratum] set_diff: params missing\n";
        return;
    }
    auto arr = params_res.value();
    auto it  = arr.begin();
    if (it == arr.end()) return;

    auto dres = (*it).get_double();
    if (dres.error()) return;
    double diff = dres.value();

    std::cout << "[stratum] difficulty=" << diff << "\n";
}

// ----- mining.set_extranonce -----
void PoolData::handle_method_set_extranonce_(simdjson::simdjson_result<simdjson::ondemand::document>& doc) {
    auto params_res = doc.value()["params"].get_array();
    if (params_res.error()) {
        std::cerr << "[stratum] set_extranonce: params missing\n";
        return;
    }
    auto arr = params_res.value();
    auto it  = arr.begin();
    if (it == arr.end()) {
        std::cerr << "[stratum] set_extranonce: empty params\n";
        return;
    }

    auto sres = (*it).get_string();
    if (sres.error()) {
        std::cerr << "[stratum] set_extranonce: first param not string\n";
        return;
    }
    std::string xnonce_hex(sres.value());

    std::vector<uint8_t> x1;
    if (hex_to_bytes_(xnonce_hex, x1) && !x1.empty()) {
        mdata_.set_xnonce1(x1.data(), x1.size());
        std::cout << "[stratum] extranonce1 len=" << x1.size() << "\n";
    }
}

// ----- response by id -----
void PoolData::handle_result_by_id_(simdjson::simdjson_result<simdjson::ondemand::document>& doc) {
    // id
    int64_t id = 0;
    auto idres = doc.value()["id"].get_int64();
    if (idres.error()) return;
    id = idres.value();

    if (id == 1) { // subscribe
        std::cout << "[stratum] subscribed\n";
        auto res_any = doc.value()["result"];
        if (res_any.error()) return;

        if (res_any.type() == json_type::array) {
            auto arr = res_any.get_array().value();
            auto it  = arr.begin();
            auto end = arr.end();

            // result[0] biasanya "ok" atau true, ambil elemen ke-2 untuk extranonce1
            if (it != end) ++it;
            if (it != end) {
                auto sres = (*it).get_string();
                if (!sres.error()) {
                    std::string xnonce_hex(sres.value());
                    std::cout << "[stratum] authorize xnonce = "<<xnonce_hex<<"\n";
                    std::vector<uint8_t> x1;
                    if (hex_to_bytes_(xnonce_hex, x1) && !x1.empty()) {
                        mdata_.set_xnonce1(x1.data(), x1.size());
                        std::cout << "[stratum] authorize: got extranonce1 len=" << x1.size() << "\n";
                    }
                }
            }
        }
        send_authorize_();
        return;
    }

    if (id == 2) { // authorize
        auto res_any = doc.value()["result"];
        if (res_any.error()) return;
        if (res_any.type() == json_type::boolean) {
            bool ok = res_any.get_bool().value();
            std::cout << "[stratum] authorize: " << (ok ? "ok" : "fail") << "\n";
        }
        return;
    }
    if (id == 999) {
        auto &d = doc.value();
        // cetak kembali json mentah
        std::cout << "[debug] raw json:\n" << d.raw_json() << "\n";
        
        auto res_any = doc.value()["result"];
        if (res_any.error()) return;
        std::cout << "[stratum] submit = " << res_any << "\n";
        return;
    }

    std::cout << "[stratum] result id=" << id << " (ok)\n";
}

void PoolData::write_json_(const std::string& s) {
    auto msg = s + "\n";
    asio::async_write(socket_, asio::buffer(msg),
        [this](std::error_code ec, std::size_t) {
            if (ec) std::cerr << "[stratum] write: " << ec.message() << "\n";
        });
}

// helper: hex -> bytes
bool PoolData::hex_to_bytes_(const std::string& hex, std::vector<uint8_t>& out) {
    auto hv = [](char c)->int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (hex.size() % 2) return false;
    out.clear();
    out.reserve(hex.size()/2);
    for (size_t i=0;i<hex.size();i+=2) {
        int hi = hv(hex[i]); int lo = hv(hex[i+1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>((hi<<4)|lo));
    }
    return true;
}

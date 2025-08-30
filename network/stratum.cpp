#include "stratum.h"
#include <iostream>

using asio::ip::tcp;

StratumClient::StratumClient(
        asio::io_context& io,
        std::string host, std::string port,
        std::string user, std::string pass,
        JobCallback on_job,
        ErrorCallback on_error)
    : resolver_(io),
      socket_(io),
      host_(std::move(host)),
      port_(std::move(port)),
      user_(std::move(user)),
      pass_(std::move(pass)),
      on_job_(std::move(on_job)),
      on_error_(std::move(on_error)) {}

void StratumClient::start() { do_connect(); }
void StratumClient::stop()  { socket_.close(); }

void StratumClient::do_connect() {
    resolver_.async_resolve(host_, port_,
        [this](std::error_code ec, tcp::resolver::results_type ep) {
            if (ec) return on_error_(ec.message());
            asio::async_connect(socket_, ep,
                [this](std::error_code ec, tcp::endpoint) {
                    if (ec) return on_error_(ec.message());
                    send_subscribe();
                    send_authorize();
                    read_loop();
                });
        });
}

void StratumClient::send_subscribe() {
    std::string msg = R"({"id": )" + std::to_string(next_id_++) + R"(, "method": "mining.subscribe", "params": ["HRminer/0.2"]})" + "\n";
    send_json(msg);
}

void StratumClient::send_authorize() {
    std::string msg = R"({"id": )" + std::to_string(next_id_++) +
                      R"(, "method": "mining.authorize", "params": [")" +
                      user_ + R"(",")" + pass_ + R"("]})" + "\n";
    send_json(msg);
}

void StratumClient::read_loop() {
    asio::async_read_until(socket_, rbuf_, '\n',
        [this](std::error_code ec, std::size_t n) {
            if (ec) return on_error_(ec.message());

            std::string line{asio::buffers_begin(rbuf_.data()),
                             asio::buffers_begin(rbuf_.data()) + n};
            rbuf_.consume(n);

            /* ------------------------------------------------- *
             * 1.  Cek apakah ini balasan share (punya "id")     *
             * ------------------------------------------------- */
            {
                static simdjson::ondemand::parser sp;
                auto padded = simdjson::padded_string(line);
                auto doc    = sp.iterate(padded);

                auto idf = doc["id"];
                if (idf.error() == simdjson::SUCCESS) {
                    /* ambil int64 dengan fallback -1 */
                    int64_t rid = -1;
                    auto rid_res = idf.get_int64();
                    if (!rid_res.error()) rid = rid_res.value();
                    auto it = pending_share_.find(rid);
                    if (it != pending_share_.end()) {
                        /* ambil bool result dengan fallback false */
                        bool ok = false;
                        auto r_res = doc["result"].get_bool();
                        if (!r_res.error()) ok = r_res.value();
                        std::string err;
                        auto errF = doc["error"];
                        if (errF.error()==simdjson::SUCCESS && !errF.is_null())
                            err = std::string(errF.at(1).get_string().value());

                        if (ok)
                            printf("[ACCEPT] nonce %s\n", it->second.c_str());
                        else
                            printf("[REJECT] nonce %s  reason: %s\n",
                                   it->second.c_str(), err.c_str());

                        pending_share_.erase(it);
                        /* tidak perlu diparse lebih jauh */
                        read_loop();
                        return;
                    }
                }

                                /* ------------- langkah 2 : balasan share TANPA id ---------- */
                auto methodF = doc["method"];
                if (!methodF.error()) {
                    auto msv = methodF.get_string();
                    if (!msv.error() && msv.value() == "mining.submit") {
                    
                        bool ok = false;
                        auto rb = doc["result"].get_bool();
                        if (!rb.error()) ok = rb.value();

                        std::string nonce = "<unknown>";
                        auto arr = doc["params"].get_array();
                        if (!arr.error()) {
                            auto n0 = arr.at(2).get_string();       // nonce hex di params[2]
                            if (!n0.error()) nonce = std::string(n0.value());
                        }

                        std::string err;
                        auto errF = doc["error"];
                        if (!errF.error() && !errF.is_null()) {
                            auto e1 = errF.at(1).get_string();
                            if (!e1.error()) err = std::string(e1.value());
                        }

                        if (ok)
                            printf("[ACCEPT (no‑id)] nonce %s\n", nonce.c_str());
                        else
                            printf("[REJECT (no‑id)] nonce %s  reason: %s\n",
                                   nonce.c_str(), err.c_str());

                        read_loop();
                        return;                 // selesai proses pesan ini
                    }
                }
            }
            /* ------------------------------------------------- *
             * 2.  Jalur lama: parsing job / control             *
             * ------------------------------------------------- */
                //printf("[DEBUG] <<< %s", line.c_str());
                /* ----------------------------------------------- *
             *  Cetak hanya bila result==null (atau error!=null)
             * ----------------------------------------------- */
            {
                static simdjson::ondemand::parser p;
                auto padded = simdjson::padded_string(line);
                auto doc    = p.iterate(padded);

                /* field "result" ada & is_null() ? */
                auto resF = doc["result"];
                bool print = false;
                if (!resF.error() && resF.is_null()) {
                    print = true;
                } else {
                    /* atau field "error" tidak null */
                    auto errF = doc["error"];
                    if (!errF.error() && !errF.is_null())
                        print = true;
                }

                if (print)
                    printf("[DEBUG] <<< %s", line.c_str());
            }
            auto res = parser_.parse(line);
            if (std::holds_alternative<Job>(res)) {
                on_job_(std::get<Job>(res));
            } else if (std::get_if<Parser::Control>(&res)
                       && std::get<Parser::Control>(res) ==
                          Parser::Control::AuthRequired) {
                //send_authorize();
            }
            read_loop();
        });
}


void StratumClient::send_json(const std::string& json) {
    asio::async_write(socket_, asio::buffer(json),
        [this](std::error_code ec, std::size_t) {
            if (ec) on_error_(ec.message());
        });
}


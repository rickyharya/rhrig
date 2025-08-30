#pragma once
#include <asio.hpp>
#include <functional>
#include <string>
#include "parser.h"
#include <unordered_map>

/** Stratum TCP client (non-TLS untuk contoh singkat). */
class StratumClient {
    
public:
    using JobCallback   = std::function<void(const Job&)>;
    using ErrorCallback = std::function<void(const std::string&)>;

    int  next_rpc_id() { return next_id_++; }

    /* register share so read_loop can map id -> nonce */
    void register_share(int64_t id, std::string nonce)
    { pending_share_[id] = std::move(nonce); }
    
    StratumClient(asio::io_context& io,
                  std::string host,
                  std::string port,
                  std::string user,
                  std::string pass,
                  JobCallback  on_job,
                  ErrorCallback on_error);

    void start();  ///< buka koneksi + subscribe
    void stop();   ///< tutup socket
    void send_raw(const std::string& s) { send_json(s); }   // reuse internal


private:
    void do_connect();
    void send_subscribe();
    void send_authorize();
    void read_loop();
    void send_json(const std::string& json);

    asio::ip::tcp::resolver resolver_;
    asio::ip::tcp::socket   socket_;
    asio::streambuf         rbuf_;

    std::string host_, port_, user_, pass_;
    Parser      parser_;

    JobCallback   on_job_;
    ErrorCallback on_error_;
    int           next_id_ = 1;
    std::unordered_map<int64_t, std::string> pending_share_;
};

#include "parser.h"
#include <limits>
#include <algorithm>
#include "miner_data.h"

using Ctrl = Parser::Control;

/* fallback helper */
template<typename T, typename U>
static inline T value_or(simdjson::simdjson_result<T> r, U fb) {
    return r.error() ? static_cast<T>(fb) : r.value();
}

std::variant<Job, Ctrl> Parser::parse(const std::string& line) {
    //Job j;
    miner_data::stratum_data j;
    try {
        auto padded = simdjson::padded_string(line);
        auto doc    = simd_.iterate(padded);

        /* ---------- balasan ber-id ---------- */
        auto method_field = doc["method"];
        if (method_field.error() != simdjson::SUCCESS) {
            int64_t id = -1;
            auto id_field = doc["id"];
            if (!id_field.error()) {
                auto id_i = id_field.get_int64();
                if (!id_i.error()) id = id_i.value();
                else {
                    auto id_u = id_field.get_uint64();
                    if (!id_u.error() &&
                        id_u.value() <= uint64_t(std::numeric_limits<int64_t>::max()))
                        id = static_cast<int64_t>(id_u.value());
                }
            }
            if (id == 1) {
                auto arr_res = doc["result"].get_array();
                
                if (arr_res.error()){
                    printf("id = 1 error\n");
                    return Ctrl::Ignore;
                }

                size_t idxt = 0;
                for (auto item_res : arr_res.value()) {
                if (item_res.error()){
                    return Ctrl::Ignore;
                }
                switch (idxt) {
                case 0:  break;
                case 1:  xnonce        = std::string(item_res.get_string().value()); break;
                }
                idxt++;
                }
                printf("[xnonce] %s\n",xnonce.c_str());
                //xnonce_str_ = xnonce;
                //j.xnonce1_size = xnonce.size() / 2;
                //hex2bin(j.xnonce1, xnonce.c_str(),4);
                j.xnonce = xnonce;
                return Ctrl::Subscribed;
            }
            if (id == 2) {
                authorized_ = value_or(doc["result"].get_bool(), false);
                return authorized_ ? Ctrl::Accepted : Ctrl::Ignore;
            }
            return Ctrl::Ignore;
        }

        /* ---------- pesan async ---------- */
        std::string_view method = method_field.get_string().value();

        if (method == "mining.set_target") {
            auto arr_res = doc["params"].get_array();
            if (arr_res.error()) return Ctrl::Ignore;

            std::string be64;
            for (auto item_res : arr_res.value()) {          // elemen 0 saja
                if (item_res.error()) return Ctrl::Ignore;
                be64 = std::string(item_res.get_string().value());
                break;
            }
            if (be64.size() != 64) return Ctrl::Ignore;      // sanity-check
            j.target = be64;

            return Ctrl::Ignore;      // tidak mengirim Job
        }

        if (method == "mining.notify") {
            auto arr_res = doc["params"].get_array();
            if (arr_res.error()) return Ctrl::Ignore;

            int p = 0;
            auto item_res = arr_res.begin();

            j.job_id   = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.version = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.prevhash = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.markelroot   = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.reverse   = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.ntime    = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.nbits   = std::string((*item_res).get_string().value()); ++item_res; p++;
            j.clean        = (*item_res).get_bool().value();  ++item_res; p++;
            j.solution = std::string((*item_res).get_string().value()); ++item_res; p++;

            /* pastikan field wajib terisi */
            if (p < 8) return Ctrl::Ignore;

            
            
            //sj.xnonce2 = (unsigned char*)malloc(xnonce1_bytes.size());
            //memcpy(sj.xnonce2, xnonce1_bytes.data(), xnonce1_bytes.size());
            //printf("sj.xnonce2 (hex): ");
            //for (int i = 0; i < 4; i++) {  // Cetak 4 byte pertama (sesuaikan ukuran jika perlu)
            //    printf("%02x ", sj.xnonce2[i]);  // %02x = 2 digit hex, leading zero
            //}
            //printf("\n");
            
            return j;
        }

        return Ctrl::Ignore;   // method lain
    }
    catch (const simdjson::simdjson_error&) {
        return Ctrl::Ignore;   // abaikan baris bermasalah
    }
}
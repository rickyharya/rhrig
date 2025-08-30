#include <iostream>
#include <string>
#include <sstream>
#include <iomanip>
#include "miner_data.h"
#include "verus/verusscan.h"
#include "pool_data.h"

std::atomic<bool> stop_hashing{false};
std::atomic<bool> solution_found{false};
std::vector<std::thread> workers;
miner_data data;


std::string bytes_to_hex(const uint8_t* data, size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; i++) {
        oss << std::setw(2) << static_cast<int>(data[i]);
    }
    return oss.str();
}

void start_hashing_job(miner_data &md, PoolData &pool, miner_data::stratum_data s, int num_threads) {
    auto snap = md.get_header_snapshot();
    solution_found = false;

    // bagi nonce space untuk tiap thread
    for (int t = 0; t < num_threads; t++) {
        workers.emplace_back([&, snap, s, t]() {
            uint8_t valid_nonce[15];
            bool found = false;

            for (uint64_t i = t ; !stop_hashing && !solution_found; i += num_threads) {
                found = scanhash_verus(i, *snap, num_threads, valid_nonce);

                if (found) {
                    solution_found = true;
                    std::cout << "[miner] target found by thread " << t << "!\n";
                    std::string nonce = bytes_to_hex(valid_nonce, 15);
                    pool.submit(s.solution, nonce, s.job_id, s.ntime);
                    std::cout << "[miner] nonce = " << nonce << "\n";
                    break;
                }
            }
        });
    }
}

void stop_hashing_job() {
    stop_hashing = true;
    for (auto &th : workers) {
        if (th.joinable()) th.join();
    }
    workers.clear();
    stop_hashing = false;
}

int main(){

    const std::string host  = "pool.verus.io";
    const std::string port  = "9998";
    const std::string user  = "REF3tXaey8owappehMzRwFZnzdkxhntDn3.test";
    const std::string pass  = "x";

    int num_threads = std::thread::hardware_concurrency(); // auto deteksi jumlah core
    if (num_threads == 0) num_threads = 2; // fallback
    miner_data md;
    PoolData pool(host, port, user, pass, md);

    pool.start();

    std::string last_job_id;

    while (true) {
        auto s = md.get_stratum_copy();

        if (!s.job_id.empty() && s.job_id != last_job_id) {
            std::cout << "\n[miner] New job detected: " << s.job_id << "\n";

            // hentikan job lama
            stop_hashing_job();

            last_job_id = s.job_id;

            // mulai job baru dengan N thread
            start_hashing_job(md, pool, s, num_threads);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    // bersih saat keluar
    stop_hashing_job();

    return 0;
    /*
    std::string job_id;
    std::string version;   
    std::string ntime;
    std::string nbits;
    std::string prevhash;
    std::string markelroot; // "merkelroot"
    std::string reverse;
    std::string solution;  
    bool clean = true;
    uint8_t xnonce1[4] = {0x12, 0x11, 0x21, 0xab};
    uint8_t target[32] = {0};
    target[3] = 0xff;

    job_id = "7b303";
    version = "04000100";
    prevhash = "ae73f2955c5f663b1510b701d3b416281b4f14cbadf85e422074c50a279aff8f";
    markelroot ="cea09e0568a40714c1c3f7c55bab516e244db1f54285a188417d569b3890566a";
    reverse = "b8d95b8780cec204cb9d44d70f50dfb1067b1dd7f0ec375b796cb2f522fd096f";
    ntime = "9042a368";
    nbits = "e132041b";
    clean = false;
    solution = "07000000000404002b188378e0deb0f11879a218be347dc01dfcac0f38e5ef1e38a189d1ba31f015c6a3b94e7a3c1516a33bae7d125c35f91b2291f9c8d8692b3e3e667a7340caad1af5b8015c64d39ab44c60ead8317f9f5a9b6c4c293af785daa5473bb2fdd5291e28f1a66022e7e0bd3116e1a1a563f95ed0f0d47de43a8e038a909c5df5d6e33160d1b75509e1e9f9c796caad8225e8d42bba20ea64269bc9582353fea3648ee18802300436fee49d30f024557eb60de2a4f132ba6bc0a8ee39fe53aff13dd668fbad23837d984039bc4ecb89e158a5a29aacf665b24b48cc4f2b479fcec3a105966269e37752d474463928753615f39ef4491e0010a04bceb83480c53919ad3e537eda710cf30c13db17eacda5845b01";

    miner_data::stratum_data strData;

    strData.job_id = job_id;
    strData.version = version;
    strData.prevhash = prevhash;
    strData.markelroot = markelroot;
    strData.reverse = reverse;
    strData.ntime = ntime;
    strData.nbits = nbits;
    strData.clean = clean;
    strData.solution = solution;

    

    data.set_xnonce1(xnonce1,4);
    data.set_target(target,32);
    data.set_header(strData);


    auto snap = data.get_header_snapshot();
    uint8_t valid_nonce[15];
    bool found = scanhash_verus(0, *snap, 4000000, valid_nonce);
    if (found) {
        printf("target found\n");
        std::string nonce = bytes_to_hex(valid_nonce,15);
        printf("nonce = %s \n",nonce.c_str());
    }
    else{
        printf("target not found\n");
        printf("target found\n");
        std::string nonce = bytes_to_hex(valid_nonce,15);
        printf("nonce = %s \n",nonce.c_str());
    }
*/

}

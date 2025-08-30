#include "miner_data.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <random>

// ===================== Utils & Helpers ======================

// Konversi 1 char hex → nibble (0..15)
static inline uint8_t hex_nibble(char c) {
    if (c >= '0' && c <= '9') return uint8_t(c - '0');
    if (c >= 'a' && c <= 'f') return uint8_t(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return uint8_t(c - 'A' + 10);
    throw std::invalid_argument("Invalid hex character");
}

// Konversi 2 char hex → 1 byte
static inline uint8_t hex_char_to_byte(char high, char low) {
    return uint8_t((hex_nibble(high) << 4) | hex_nibble(low));
}

// Konversi string hex → vector<uint8_t> (panjang harus genap)
static std::vector<uint8_t> hex_to_bytes(const std::string& hex) {
    if (hex.size() % 2 != 0) {
        throw std::invalid_argument("Hex string must have even length");
    }
    std::vector<uint8_t> bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        bytes.push_back(hex_char_to_byte(hex[i], hex[i + 1]));
    }
    return bytes;
}

// Swap 32-bit endian
static inline uint32_t swap_endian32(uint32_t v) {
    return ((v >> 24) & 0x000000FF) |
           ((v >> 8)  & 0x0000FF00) |
           ((v << 8)  & 0x00FF0000) |
           ((v << 24) & 0xFF000000);
}

// Gabungkan 4 byte → u32 (little-endian)
static inline uint32_t u32_from_le_bytes4(const uint8_t* p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

// Gabungkan 4 byte → u32 (big-endian)
static inline uint32_t u32_from_be_bytes4(const uint8_t* p) {
    return ((uint32_t)p[0] << 24)
         | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)
         |  (uint32_t)p[3];
}

// Parse hex (≥4 byte) → u32 LE
static uint32_t hex_to_uint32_le(const std::string& hex) {
    auto v = hex_to_bytes(hex);
    if (v.size() < 4) throw std::invalid_argument("Hex too short for uint32");
    return u32_from_le_bytes4(v.data());
}

// Parse hex (≥4 byte) → u32 BE
static uint32_t hex_to_uint32_be(const std::string& hex) {
    auto v = hex_to_bytes(hex);
    if (v.size() < 4) throw std::invalid_argument("Hex too short for uint32");
    return u32_from_be_bytes4(v.data());
}

// Salin 32-byte (big-endian bytes) menjadi 8 word 32-bit.
// Param:
//  - dst_words : tujuan 8 word
//  - src_bytes: sumber 32 byte (big-endian per-byte seperti umumnya dari pool)
//  - word_endian_le : jika true, tulis word dalam little-endian (umum untuk hashing internal)
static void bytes32_to_u32words8(const uint8_t* src_bytes, uint32_t* dst_words, bool word_endian_le) {
    for (size_t i = 0; i < 8; ++i) {
        const uint8_t* b = src_bytes + i*4;
        uint32_t w_be = u32_from_be_bytes4(b);
        dst_words[7-i] = word_endian_le ? swap_endian32(w_be) : w_be;
    }
}

uint32_t random_u32() {
    static std::random_device rd;   // ambil seed dari OS
    static std::mt19937 gen(rd());  // Mersenne Twister 32-bit RNG
    static std::uniform_int_distribution<uint32_t> dist(0, UINT32_MAX);

    return dist(gen);
}

// ===================== miner_data impl ======================

miner_data::miner_data() = default;
miner_data::~miner_data() = default;

bool miner_data::set_header(const stratum_data& str) {
    {
        std::lock_guard<std::mutex> lk(meta_mtx_);
        stratum_ = str;
        // Bangun header baru berbasis stratum_ & extra_
        auto new_hdr = build_header_locked_();
        if (!new_hdr) return false;
        // Swap atomik snapshot untuk hasher (C++11: atomic_store ke pointer biasa)
        std::atomic_store(&hdr_, std::shared_ptr<const header>(std::move(new_hdr)));
    }
    return true;
}

bool miner_data::set_target(const uint8_t* target, size_t len) {
    if (!target || len != 32) return false; // target harus 32 byte
    {
        std::lock_guard<std::mutex> lk(meta_mtx_);
        std::copy(target, target + 32, extra_.target.begin());

		//printf("target extra = ");
        //for (size_t i = 0; i < 32; i++) {
        //   printf("%02X ", extra_.target[i]);
        //}
        //printf("\n");
        // Target berubah → bangun header baru
        auto new_hdr = build_header_locked_();
        if (!new_hdr) return false;
        std::atomic_store(&hdr_, std::shared_ptr<const header>(std::move(new_hdr)));
    }
    return true;
}

bool miner_data::set_solution(const std::string& solution) {
    std::lock_guard<std::mutex> lk(meta_mtx_);
    stratum_.solution = solution;
    return true;
}

std::shared_ptr<const miner_data::header> miner_data::get_header_snapshot() const {
    return std::atomic_load(&hdr_);
}

miner_data::stratum_data miner_data::get_stratum_copy() const {
    std::lock_guard<std::mutex> lk(meta_mtx_);
    return stratum_;
}

miner_data::extra miner_data::get_extra_copy() const {
    std::lock_guard<std::mutex> lk(meta_mtx_);
    return extra_;
}

void miner_data::set_xnonce1(const uint8_t* p, size_t len) {
    std::lock_guard<std::mutex> lk(meta_mtx_);
    extra_.xnonce1.assign(p, p + len);

    // Jika xnonce1 mempengaruhi header (mis. mempengaruhi coinbase/merkleroot),
    // bangun header baru juga:
    auto new_hdr = build_header_locked_();
    if (new_hdr) {
        std::atomic_store(&hdr_, std::shared_ptr<const header>(std::move(new_hdr)));
    }
}

// ===================== Builder ======================
//
// NOTE Penting tentang layout:
// - Banyak miner/hasher Verus memakai 140 bytes (35 word) sebagai header input.
// - Indeks di bawah adalah CONTOH UMUM. Sesuaikan dengan implementasi hasher kamu:
//     data[0]  : version (u32, LE word untuk internal)
//     data[1..8]   : prevhash (32B) -> 8 word
//     data[9..16]  : merkle/merkleroot (32B) -> 8 word
//     data[17..24] : "reverse"/sapling roots/dsb (32B) -> 8 word (opsional, jika protokolmu demikian)
//     data[25] : nTime (u32, LE word internal)
//     data[26] : nBits (u32, LE word internal)
//     data[27] : xnonce1 (u32 pertama, jika dipakai; sisanya akan dirangkai saat hashing)
//     data[30] : NONCE_OFT (nonce 32-bit di banyak implementasi; periksa definisi hasher-mu!)
//     data[35] : sering diisi padding 0x80 (jika pre-expansion seperti SHA style)
// - Jika hasher ccminer versimu pakai offset lain (mis. EQNONCE_OFFSET=30), pastikan sinkron.
//
std::shared_ptr<miner_data::header> miner_data::build_header_locked_() const {
    auto h = std::make_shared<header>();

    // -------- 1) Version, nTime, nBits (pool kirim hex BE; internal word biasanya LE) --------
    // Jika dari pool BE-hex, parse sebagai BE u32, lalu swap ke LE untuk ditaruh ke word LE.
    // Jika internalmu butuh BE word, tinggal ganti tanpa swap.

    // VERSION (4B hex)
    if (!stratum_.version.empty()) {
        auto ver_bytes = hex_to_bytes(stratum_.version);
        if (ver_bytes.size() < 4) throw std::invalid_argument("version hex must be 4 bytes");
        uint32_t ver_be = u32_from_be_bytes4(ver_bytes.data());
        h->data[0] = swap_endian32(ver_be); // jadikan LE word internal
    }

    // NTIME (4B hex)
    if (!stratum_.ntime.empty()) {
        auto ntime_bytes = hex_to_bytes(stratum_.ntime);
        if (ntime_bytes.size() < 4) throw std::invalid_argument("ntime hex must be 4 bytes");
        uint32_t ntime_be = u32_from_be_bytes4(ntime_bytes.data());
        h->data[25] = ntime_be;//swap_endian32(ntime_be);
    }

    // NBITS (4B hex)
    if (!stratum_.nbits.empty()) {
        auto nbits_bytes = hex_to_bytes(stratum_.nbits);
        if (nbits_bytes.size() < 4) throw std::invalid_argument("nbits hex must be 4 bytes");
        uint32_t nbits_be = u32_from_be_bytes4(nbits_bytes.data());
        h->data[26] = nbits_be;//swap_endian32(nbits_be);
    }

    // -------- 2) prevhash (32B), merkleroot (32B), reverse (32B opsional) --------
    // Umumnya pool kirim 32B sebagai big-endian byte order per 32-bit chunk.
    // Kita konversi ke 8 word. Banyak hasher butuh LE word internal, jadi swap.

    if (!stratum_.prevhash.empty()) {
        auto prev_bytes = hex_to_bytes(stratum_.prevhash);
        if (prev_bytes.size() != 32) throw std::invalid_argument("prevhash hex must be 32 bytes");
        bytes32_to_u32words8(prev_bytes.data(), &h->data[1], /*word_endian_le=*/true);
    }

    if (!stratum_.markelroot.empty()) {
        auto merkle_bytes = hex_to_bytes(stratum_.markelroot);
        if (merkle_bytes.size() != 32) throw std::invalid_argument("merkleroot hex must be 32 bytes");
        bytes32_to_u32words8(merkle_bytes.data(), &h->data[9], /*word_endian_le=*/true);
    }

    if (!stratum_.reverse.empty()) {
        auto rev_bytes = hex_to_bytes(stratum_.reverse);
        if (rev_bytes.size() != 32) throw std::invalid_argument("reverse hex must be 32 bytes");
        bytes32_to_u32words8(rev_bytes.data(), &h->data[17], /*word_endian_le=*/true);
    }

    // -------- 3) xnonce1 (opsional) ke data[27] word pertama --------
    if (!extra_.xnonce1.empty()) {
        // Ambil 4 byte pertama saja; sisa 11 byte nonce akan disusun saat hashing (nonceSpace 15B)
        uint8_t buf[4] = {0,0,0,0};
        size_t cpy = std::min<size_t>(4, extra_.xnonce1.size());
        std::memcpy(buf, extra_.xnonce1.data(), cpy);
        // Pool sering memberi bytes apa adanya; kita simpan sebagai LE word internal:
        h->data[27] = u32_from_le_bytes4(buf);
    }

    if (!stratum_.solution.empty()) {
        auto solution_bytes = hex_to_bytes(stratum_.solution);
        if (solution_bytes.size() < 32) throw std::invalid_argument("merkleroot hex must be 32 bytes");
        memcpy(&h->solution,solution_bytes.data(),1347);
        //bytes32_to_u32words8(merkle_bytes.data(), &h->data[9], /*word_endian_le=*/true);
    }

    // -------- 4) Padding / sentinel sesuai kebutuhan hasher --------
    // Banyak kode menaruh 0x80 sebagai sentinel SHA-style, tapi di ccminer verus
    // sering pre-process sendiri. Jika memang butuh, sesuaikan:
    // h->data[35] = 0x80; // aktifkan jika memang diperlukan oleh pipeline-mu

    // -------- 5) Target: 32 byte → 8 word --------
    {
        // Pool umumnya kirim target sebagai 32B big-endian (mirip BN).
        // scanhash_verus membandingkan vhash[7] <= ptarget[7] (LE word).
        // Jadi simpan sebagai LE word:
        bytes32_to_u32words8(extra_.target.data(), h->target.data(), /*word_endian_le=*/false);
        printf("target header = ");
        for (size_t i = 0; i < 8; i++) {
           printf("%08X ", h->target[i]);
        }
        printf("\n");
    }

    uint32_t rnd = random_u32();
    h->data[32] = rnd;

    // -------- 6) Metadata --------
    h->job_id = stratum_.job_id;

    return h;
}

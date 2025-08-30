#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class miner_data {
public:
    // --- Data dari parser/pool (boleh dibaca luar via getter) ---
    struct stratum_data {
        std::string job_id;
        std::string version;     // hex 4-byte
        std::string ntime;       // hex 4-byte (big-endian teks dari pool)
        std::string nbits;       // hex 4-byte (big-endian teks dari pool)
        std::string prevhash;    // hex 32-byte
        std::string markelroot;  // (typo dari merkleroot); hex 32-byte
        std::string reverse;     // hex 32-byte (jika dipakai)
        std::string solution;    // opsional, untuk submit balik
        bool clean = true;
        std::string xnonce;
        std::string target;
    };

    // Hindari raw pointer; gunakan container yang jelas pemiliknya
    struct extra {
        std::vector<uint8_t> xnonce1;        // panjang tergantung pool
        std::array<uint8_t, 32> target{};    // target 32 byte (umumnya big-endian dari pool)
    };

    // Snapshot header final untuk hashing (immutable bagi hasher)
    struct header {
        // Buffer kerja 64 word (cukup besar; hanya 35 word pertama dipakai untuk 140 bytes klasik)
        std::array<uint32_t, 64> data{};       // block header expanded / work buffer
        std::array<uint32_t, 8>  target{};     // target sebagai 8 word (endianness konsisten)
        std::array<uint8_t, 1347> solution{};  // buffer solusi (maks)
        // Metadata opsional
        std::string job_id;
        uint32_t height = 0;
    };

public:
    miner_data();
    ~miner_data();

    // Dipanggil parser saat job baru datang — membangun snapshot header baru
    bool set_header(const stratum_data& str);
    bool set_target(const uint8_t* target, size_t len);  // update 'extra.target' + regen header
    bool set_solution(const std::string& solution);      // simpan solusi (opsional)

    // Getter aman-thread:
    // - Hasher ambil snapshot header terbaru untuk dipakai tanpa lock
    std::shared_ptr<const header> get_header_snapshot() const;

    // - Komponen lain boleh membaca data stratum/extra (copy keluar, dilindungi mutex)
    stratum_data get_stratum_copy() const;
    extra        get_extra_copy()   const;

    // Update xnonce1 (mis. saat subscribe/authorize)
    void set_xnonce1(const uint8_t* p, size_t len);

    // Jika kamu butuh copy langsung (bukan shared_ptr)
    header get_header_copy() {
        std::lock_guard<std::mutex> lock(meta_mtx_);
        return header_; // copy aman untuk thread
    }

private:
    // ----- State -----
    mutable std::mutex meta_mtx_;
    stratum_data stratum_{};
    extra        extra_{};
    header       header_; // state internal non-snapshot (boleh dipakai builder)

    // Header snapshot untuk hasher — simpan shared_ptr biasa,
    // aksesnya via atomic_load/atomic_store (C++11 compatible).
    std::shared_ptr<const header> hdr_;

    // Helper untuk membangun header snapshot baru dari stratum_ & extra_
    // (dipanggil saat meta_mtx_ sudah dikunci)
    std::shared_ptr<header> build_header_locked_() const;
};

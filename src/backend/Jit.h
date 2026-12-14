// LightIR modüllerini host CPU için agresif optimize edip JIT'leyen motor.
// Felsefe: derleme yavaş olabilir, üretilen kod en hızlı olmalı.
#pragma once

#include "lightir/IR.h"

#include <memory>
#include <string>

namespace saqut::backend {

struct JitOptions {
    unsigned optLevel = 3;  // 0..3 (LLVM pass pipeline)
    bool dumpLLVM = false;  // optimize edilmiş LLVM IR'ı stderr'e yaz
    bool debugger = false;  // JIT kodunu gdb/lldb'ye kaydet (DWARF ile birlikte)
    bool rcOpt = true;      // HeavyIR rc-opt geçişi (yalnızca -O1 ve üstü; --no-rc-opt kapatır)
    bool asan = false;      // JIT kodunu AddressSanitizer ile enstrümante et (ASan'lı saqut gerekir)
};

class Jit {
public:
    // Hata durumunda nullptr döner, mesaj `error`a yazılır.
    static std::unique_ptr<Jit> create(const JitOptions &opts, std::string &error);
    ~Jit();

    // Host (C++) fonksiyonunu/verisini JIT koduna isimle aç: FFI/call_host'un temeli.
    // LightIR tarafında `Linkage::Extern` bir declare ile çağrılır.
    bool defineHost(const std::string &name, void *addr, std::string &error);

    // Modülü çevir, optimize et, JIT'e ekle. Başarısızsa false + error.
    bool add(const lir::Module &m, std::string &error);

    // Derlenmiş fonksiyonun adresi (ilk lookup'ta makine kodu üretilir).
    void *lookup(const std::string &name, std::string &error);

    template <typename Fn> Fn get(const std::string &name, std::string &error) {
        return reinterpret_cast<Fn>(lookup(name, error));
    }

    const std::string &hostCPU() const;
    const std::string &hostTriple() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    Jit();
};

// AOT: LightIR modülünü host için optimize edip ELF object dosyası olarak yaz
// (DWARF dahil; debug bilgisi modülde varsa). Linkleme sürücünün işi.
bool emitObject(const lir::Module &m, const JitOptions &opts, const std::string &path, std::string &error);

} // namespace saqut::backend

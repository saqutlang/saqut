// .hir dosyaları için sürücü: çalıştır, biçimle, indir, test et.
#pragma once

#include "backend/Jit.h"
#include "heavyir/HIR.h"
#include "heavyir/RcOpt.h"

#include <string>
#include <vector>

namespace saqut::driver {

// HeavyIR -> LightIR -> LLVM -> çalıştır. @main sonrası canlı ayırma kalırsa 3 döner.
int hirRun(const char *path, const backend::JitOptions &opts, bool dumpLIR, bool timing);
int hirFmt(const char *path);
// AOT: yürütülebilir dosya üret (opts.debugger = -g: DWARF + .saqut_debug)
int hirBuild(const char *path, const backend::JitOptions &opts, const char *outPath);
int hirLower(const char *path);

// rc-opt geçişini (opts.optLevel >= 1 && opts.rcOpt ise) modül üzerinde yerinde uygula. Modülü değiştirir:
// -O0 / kapalı koşular için ayrı (taze) bir modül kullanın.
hir::RcOptStats applyRcOpt(hir::Module &m, const backend::JitOptions &opts);

// Frontend'ler için: hazır (verify edilmiş) HeavyIR modülünü çalıştır / AOT derle.
int runModule(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing,
              const std::vector<std::string> &args);
int buildModule(const hir::Module &m, const backend::JitOptions &opts, const std::string &outPath); // indirgenmiş LightIR'ı yazdır

// tests/hir/*.hir (çıktı/panic/sızıntı), tests/neg-hir/*.hir (verifier), tur testleri.
// Başarısız test sayısını döner.
int hirTests(const backend::JitOptions &opts);

} // namespace saqut::driver

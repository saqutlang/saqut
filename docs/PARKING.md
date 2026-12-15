# PARKING — ertelenen işler

> Kaynak: repodaki `PARKING.md` + proje sohbeti 2026-12-14. Kural (Handoff #23): bir özellik ancak hedef programlardan
> biri onsuz yazılamıyorsa eklenir; fikirler buraya.

| # | İş | Neden | Ne zaman | İlgili |
|---|---|---|---|---|
| P2 | **AOT çıktısı ASan ile** (`libsaqutrt.a` ASan'lı + AOT'ye `asan`) | "ASan temiz" bugün yalnızca JIT | kalıcı frontend sonrası (öneri) | Q8 |
| P3 | **rc-opt bloklar ve fonksiyonlar arası** | takas deseni ancak sahiplik aktarımıyla elenir | #39 (borrow + Perceus) sonrası değerlendirilir | — |
| P4 | **lld'yi gömmek** | sistem `c++`/GNU ld bağımlılığı ve `-Wl,-O0` kalksın | belirsiz | — |
| P5 | **lldb Python biçimlendirici** | dizi elemanları doğrudan görünsün | `saqut dap` ile | Q12 |
| P6 | **Unsafe paylaşım** (thread'ler arası engelsiz) | #30 engelsiz paylaşıma izin vermiyor | belirsiz | #30 |
| P7 | **`collect_cycles()`** | `weak T` dışında döngü toplama | belirsiz | #40 |
| P8 | **Paket/manifest ayrıntısı** | manifest yalnızca dış bağımlılık olduğunda gerekli | belirsiz | #21, #45 |
| P9 | **`HIR.h` / `namespace hir` adlarının STYLE'a göre yeniden adlandırılması** | STYLE kısaltma yasağı (`hir`) mevcut adlarla çelişiyor | şimdilik ertelendi | C13 |

## Gelecek yönü (karar verildi, takvimi yok)

M:N zamanlayıcı (v2.0'da tek OS thread, #29), AOT/wasm hedefleri (#27), yerleşik paket aracı (#21), `saqut dap` (#22),
runtime'ın bitcode olarak gömülmesi (#35 `call_runtime`). Ayrıntı: `HANDOFF.md` §4.

# PARKING — ertelenen işler

- **lld'yi derleyip saqut'a gömmek.** AOT'de sistemin `c++`/GNU ld bağımlılığını ve `-Wl,-O0` geçici
  çözümünü (GNU ld'nin string sonek birleştirmesi `.debug_str_offsets`'i bozuyor) kaldırmak için.
- **lldb Python biçimlendirici betiği.** Dizi elemanlarını `frame variable` içinde doğrudan listelemek için
  (şimdi `parray N a->data` gerekiyor). İleride `saqut dap` ile birlikte ele alınacak.
- **HeavyIR için resmi Builder API'si.** frontend0 `Gen.cpp`'deki `emit` yardımcısı yerine backend'de kalıcı ve
  belgelenmiş bir `src/heavyir/Builder.h` (LightIR Builder'ının karşılığı; komut oluşturma, tip denetimi, konum
  bağlama). HeavyIR komutlarını bugün yalnızca `Parser.cpp` ve frontend0 kuruyor. **Kalıcı frontend'den önce yapılacak.**
- **AOT çıktısının ASan ile derlenebilmesi.** Şu an ASan yalnızca JIT koşusunu kapsıyor (ASan'lı `saqut` içinde JIT kodu
  enstrümante oluyor; AOT nesnesi ve `libsaqutrt.a` değil). `libsaqutrt.a`'nın ASan'lı sürümü + AOT nesnesine `asan`
  verilmesi gerekir.
- **rc-opt'un bloklar arası ve fonksiyonlar arası sürümü.** Bugünkü geçiş yalnızca aynı blok içinde, iki tutucu kuralla
  çalışıyor (`docs/heavyir-lowering.md` "rc-opt"). sort'taki takas (`array_get` → `retain` → `array_set` → `release`)
  gibi desenler ancak sahiplik aktarımı/taşıma çözümlemesiyle (blok ve çağrı ötesi) elenebilir.

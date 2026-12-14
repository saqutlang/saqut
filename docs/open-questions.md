# Açık sorular (tekilleştirilmiş)

> Kaynaklar: `frontend0.md` §5 (FE0-Qn), eski `open-questions.md` (OQn), `frontend1.md` §4 (FE1-Qn), `Handoff.txt`,
> proje sohbeti 2026-12-14. Öneriler ajanındır, karar değildir. Büyük kararları saQut verir.
> Numaralar sabit; kapanan soru silinip altta "Kapananlar"a taşınır.

## A. Backend / HeavyIR sözleşmesi

**Q1. İç kapsam yerelleri için `uninit` nasıl açılsın?** — FE1-Q1, FE1-Q5
`init` sadece U durumunda geçerli; döngü/if içindeki yerel M'e düşüyor.
Seçenekler: (a) `release $x` U'ya döndürsün, (b) yeni `kill $x` komutu, (c) kapsam başına yeni `$değişken`.
Ajanın önerisi: (b). Kalıcı frontend de aynı sorunla karşılaşacak.

**Q3. HeavyIR için ortak `Builder` API'si açılsın mı?** — FE0-Q3, OQ1
Ajanın önerisi: evet, kalıcı frontend'den önce. frontend silindi (#26); HeavyIR'ı tek kuran `Parser.cpp` kalıyor;
kalıcı frontend #44 gereği kütüphane olacak. PARKING P1 ile çelişki: `CONFLICTS.md` C7.

## B. Dil tasarımı (kalıcı frontend)

**Q4. Struct alanları referans içerebilsin mi?** — FE0-Q4, OQ2, FE1-Q3
Backend hazır (`uninit_struct.hir`). İzin verilirse struct kopya/atama/geçirmede RC kuralları genişler.
Önce "struct değer mi, referans mı anlamı" kararı gerekiyor.

**Q5. Parametreler değişmez kalsın mı?** — FE0-Q8, OQ6
Ajanın önerisi: değişmez kalsın (parametre ödünç, kopya sahipli yerel). #39 (borrow parametre varsayılanı) ile uyumlu.

**Q6. Kalıcı frontend'in kalan sözdizimi kararları** — Handoff "SIRADAKİ", FE0 §4
OOP/generics/modüller kapandı (#41–#47). Kalan: veri tipleri, `auto`, for-each. frontend0'da eksikliği hissedilenler
(ajan gözlemi): karakter sabiti, `+=`/`++`, alan daraltma, alt string/string oluşturucu, `?:` ve dizi sabiti.

## C. Test ve araçlar

**Q8. AOT için ASan** — FE0-Q6, OQ4. Ajanın önerisi: evet, kalıcı frontend sonrası. (PARKING P2)

**Q9. Mutasyon taraması CI'a taşınsın mı, anahtarlar üretim ikilisinden çıksın mı?** — FE0-Q7, OQ5, FE1-Q4
Ajanın önerisi: evet, `-DSAQUT_MUTATION_TESTS`. frontend silindi; yalnızca `SAQUT_RCOPT_MUTATE` kaldı (Q11).

**Q11. frontend0 silinince RC kurallarının güvencesi ne olacak?** — yeni (#26'nın sonucu)
12 RC kuralının mutasyon kanıtı (`FE0_MUTATE`) ve `tests/sqt` (140 test, use-after-free yakalayan "junk" testleri dahil)
frontend0'a bağlı. Kalıcı frontend gelene kadar frontend kaynaklı RC hatalarını yakalayan test olmayacak.
Seçenekler: (a) kabul et, kalıcı frontend aynı 12 kuralı ve mutasyon taramasını baştan kursun (kabul kriteri olarak);
(b) silmeden önce sqt programlarını kalıcı frontend için kaynak (.sqt) olarak sakla, IR'ları değil.
Öneri: (a) + 12 kural `heavyir-ownership.md` §b'de zaten yazılı olduğundan kalıcı frontend promptunda "12 mutasyonun hepsi yakalanmalı" kabul şartı.
Not: #26 "fixture saklanmaz" diyor; (b) bununla çelişiyorsa düşer.
**KAPANDI (2026-12-14): seçenek (a). Frontend silindi (#307), kanıt kaybı #307 raporunda kayıtlı. Kalıcı frontend'de 12 mutasyonun hepsinin yakalanması kabul şartı (#312, CI #308).**

## D. Debug / DAP

**Q12. DAP gereksinimleri** — proje sohbeti 2026-12-14
- Green thread'ler debugger'da thread olarak görünsün mü, nasıl (liblldb'de OS thread değiller)?
- Move edilmiş değişken debugger'da "taşındı" diye nasıl gösterilsin (DWARF'ta ne taşınacak)?

## E. Sadece onay bekleyen

**Q10. `heavyir-ownership.md` ayrı belge olsun mu?** — FE0-Q5, OQ3. Kapanmış kararlarda #9; saQut onaylarsa madde silinir.

## Kapananlar

- FE0-Q1a geç başlatılan yerel → `uninit` + `init` (#10). FE0-Q1b uzunluklu dizi → `array_new_zero` (#11).
- **Q2** sort'taki RC farkı → yön: önce borrow parametre varsayılanı, sonra Perceus reuse (#39). rc-opt'a 3. kural seçilmedi.
- **Q7** eşzamanlılık iletişim modeli → move / copy / share / `mutex<T>` (#30).

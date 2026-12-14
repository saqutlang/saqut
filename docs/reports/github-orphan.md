# GitHub orphan dal raporu (2026-12-14)

## Adım 1 — Hazırlık
Proje git deposu değildi; `git init -b v2` yapıldı, `.gitignore` yazıldı (build/, build-asan/, dist/, llvm/, llvm-install*/, *.o/*.a/*.so/*.ll, .cache/, .env*, anahtarlar). LICENSE'a dokunulmadı (zaten yok).
İzlenen: 186 dosya, ~1,3 MB (src/, tests/, docs/, scripts/, bench/, examples/, .vscode/, CMakeLists.txt, main.cpp, PARKING.md, release.sh).
SON DURUM: Adım 1 bitti, sıradaki Adım 2

## Adım 2 — Baseline commit
Testler: normal `./build/saqut test` → "tüm testler geçti" (çıkış 0); ASan `./build-asan/saqut test` → "tüm testler geçti" (çıkış 0). Başarısız test yok. `scripts/fe0_mutation.sh` bu görevde koşturulmadı.
Commit: 30d63de "v2 baseline"
SON DURUM: Adım 2 bitti, sıradaki Adım 3

## Adım 3 — Remote ve orphan dal
Push: dal `v2` (30d63de), etiket `v2.0.0-alpha` (30d63de). Force-push yok.
Ortak ata: `git merge-base origin/1.0.1 origin/v2` çıktı vermedi (rc=1).
SAPMA: Uzak depoda `main` yok; varsayılan dal `origin/1.0.1`. Hash: 09140a6ec40d65f2a108174a35173c551dac6bd1 (push öncesi = sonrası). Diğer tüm uzak dal/etiketler de aynı.
SON DURUM: Adım 3 bitti

## Sorular
1. (Çözüldü) Doğrulama 1.0.1 üzerinden yeterli (kullanıcı onayı).
2. (Çözüldü) LLVM kurulumu docs/BUILD.md içinde belgelendi.
3. (Çözüldü) Rapor ve docs/BUILD.md aynı commit ile v2 dalına girdi.

## Ek: sır taraması (HEAD, v2 içeriği)
Token/parola/özel anahtar/API anahtarı biçimleri, atama kalıpları, anahtar dosya adları, e-posta, ev dizini ve IP için eşleşme yok; "token" yalnızca lexer/parser kodunda geçiyor.
Bulgu: v2 baseline commit'inin yazar/committer alanında git yapılandırmasındaki ad ve e-posta var (public). İçerik sızıntısı değil, meta veri.
SON DURUM: Ek adım bitti

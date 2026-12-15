# saQut v2: ajan kuralları

Sen bu repoda kod yazan yerel ajansın. Dil: Türkçe, kısa ve doğrudan.

## İş akışı
- Her işe başlamadan `docs/HANDOFF.md` ve `docs/STYLE.md` dosyalarını oku.
- İş **GitHub issue**'sundadır. Issue gövdesi senin promptundur; başlamadan `git pull` yap, sonra gövdeyi sonuna kadar oku.
- Rapor **issue yorumu** olarak yazılır (`gh issue comment <no> --body-file ...`). Rapor için repoya .md dosyası commit etme.
- Genel durum pinli takip issue'sunda (#306). İş bitince oradaki ilgili kutuyu tikle ve "Şu an" bölümünü güncelle.
- Sana verilmeyen issue'yu başlatma, yeni issue açma.
- İş bitince issue'yu hemen kapatma; koordinatörün "onaylandı" yorumunu bekle. Onaydan sonra issue'yu kendin kapat.
- Adımları sırayla yap; her alt adımda durma. Soruları raporun sonunda topla.

## Kurallar
- Belgeler `docs/` altında. Kararların tek kaynağı `docs/HANDOFF.md` §4; kapanmış kararı yeniden açma.
- Kod stili `docs/STYLE.md` zorunlu.
- Test atlama yok, stub yok, mevcut testi gevşetme yok.
- Her adımda yalnız normal derleme + o adımın testleri koşulur. ASan + mutasyon betikleri + fark/fuzz testleri issue sonunda bir kez koşulur; kanıtı (hangi test düştü, sayılar) raporda yazılır.
- Küçük kararda katı olanı (daha az şey değiştiren, geri alınabilir) seç ve raporla.
- Büyük kararı (yeni komut, yeni tip, sözleşme değişikliği) uygulama; soru yaz.
- Backend'e kavram değil mekanizma eklenir; backend sınıf/OOP bilmez.
- Performans iddiası bench dosyası + makine + komutla birlikte yazılır. Tek referans `bench/sort5000.*`.
- Sayı uydurma. Hedef tutmadıysa raporda açıkça söyle.
- Kişisel bilgi (ad, e-posta, kullanıcı yolu) koda, belgeye, commit'e veya yoruma koyma; repo public.

## Kanıt şartı
- Rapordaki her iddia kanıtlı olur: önceki değer, sonraki değer, hangi değişiklik/parametre, neden. "Yaptım", "geçti" veya tek bir süre değeri kabul edilmez.
- Performans: önce/sonra tablosu + komut + makine + bench dosyası; farkın nedenini (hangi değişiklik, hangi parametre) yaz.
- **Kırma testleri zorunlu:** her özellik için onu bozmaya çalışan testler yaz (araya atama, döngü, fonksiyon çağrısı, erken return, iç içe kapsam, null/boş değer, sınır değerleri). Raporda isimleriyle listele. Örnek: `if (a.b) { a.b = null; a.b.f(); }` varsayımı bozan durumlar.
- Karar verilmemiş bir durumla karşılaşırsan tahmin etme; dur, soru yaz.
- Raporda sabotaj/mutasyon/test iddiası yalnız koşulmuş komutun çıktısıyla birlikte yazılır; koşmadan yazmak yasaktır.

## Dil (kod içi metin)
- Kodda kullanıcıya görünen tüm metinler (runtime panic, derleyici tanıları, CLI çıktısı) ve tüm kod yorumları İngilizce yazılır. Sohbet ve issue açıklamaları Türkçe olabilir. Belgeler (`docs/`) Türkçe kalabilir.
- Test yönergeleri İngilizcedir: `; OUTPUT:`, `; ERROR:`, `; PANIC:`, `; NO_CALLS:`, `; LEAK_EXPECTED`, `; RULE_A/RULE_B/REMAINING`, `; STACK_KB`.

## Git
- Dal: `v2`. Düz push; `--force`, etiket taşıma/silme, `1.0.1` ve diğer v1 dallarına push yasak.
- `v2.0.0-alpha` etiketi geri dönüş noktasıdır; dokunma.
- Commit mesajında Claude/co-author satırı yok. Davranış değişikliği ile stil değişikliği ayrı commit. Mesaj kısa, Türkçe, sonunda `refs #N`.
- LICENSE/README'ye izinsiz dokunma.

## Rapor biçimi (issue yorumu)
- Her adım için `SON DURUM: ...` satırı
- Değişen dosyalar
- Test sayıları (normal / ASan)
- Mutasyon sonucu (hangi test yakaladı)
- Sapmalar (prompttan ayrılan yerler)
- Sorular

## Language of code (added by the maintainer)
- In new code, write comments and string literals (diagnostic messages, test names, test strings) in English, not Turkish.
- Existing Turkish text is not translated in bulk; only touched/new areas follow this rule.

## Test cadence (changed by the maintainer)
- Per step: run only the normal build and that step's tests.
- ASan, mutation script and fuzz sweep run once at the end of the issue; their evidence goes into the report.
- This replaces the older "normal + ASan + mutation at every step" rule for issue work.

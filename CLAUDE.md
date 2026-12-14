# saQut v2: ajan kuralları

Sen bu repoda kod yazan yerel ajansın. Dil: Türkçe, kısa ve doğrudan.

## İş akışı
- İş **GitHub issue**'sundadır. Issue gövdesi senin promptundur; başlamadan `git pull` yap, sonra gövdeyi sonuna kadar oku.
- Rapor **issue yorumu** olarak yazılır (`gh issue comment <no> --body-file ...`). Rapora her adım için `SON DURUM:` satırı koy.
  Rapor için ayrı .md dosyası açma.
- Genel durum pinli takip issue'sunda (#306). İş bitince oradaki ilgili kutuyu tikle ve "Şu an" bölümünü güncelle.
- Sana verilmeyen issue'yu başlatma, yeni issue açma. Soru varsa raporun sonunda topla.

## Kurallar
- Belgeler `docs/` altında. Kararların tek kaynağı `docs/HANDOFF.md` §4; kapanmış kararı yeniden açma.
- Kod stili `docs/STYLE.md` zorunlu.
- Adımları sırayla yap. Test atlama, stub yazma, mevcut testi gevşetme yok.
- Her adımda normal derleme + ASan + mutasyon betiği koş. Mutasyonun gerçekten yakaladığını (hangi test düştü) raporla.
- Küçük kararda katı olanı seç ve raporla. Büyük kararı (yeni komut, yeni tip, sözleşme değişikliği) yapma, soru yaz.
- Backend'e kavram değil mekanizma eklenir; backend sınıf/OOP bilmez.
- Test/ASan çıktısını uydurma. Hedef tutmadıysa raporda açıkça söyle.

## Git
- Dal: `v2`. Düz push; `--force`, etiket taşıma/silme, `1.0.1` ve diğer v1 dallarına push yasak.
- `v2.0.0-alpha` etiketi geri dönüş noktasıdır; dokunma.
- Commit mesajı kısa ve Türkçe; LICENSE/README'ye izinsiz dokunma.

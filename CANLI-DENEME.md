# Canlı deneme listesi

Otomatik testler gerçek oyunu, gerçek Discord'u ve gerçek pencereyi kapsamaz. Bu liste onları elle denemek içindir. Sırayla git; bir adım tutmazsa dur, saatini ve `client/bin/logs/` içindeki o günün logunu not et.

## 1. Hazırlık

- [ ] Veritabanını yedekle: `Discord/` içinde `./Backup-MySql.ps1 -Database raksamp`
- [ ] Eski `RakSAMPClient.exe` ve `RakSAMPClient.xml` dosyalarının kopyasını sakla
- [ ] Backend'i ve client'ı **birlikte** güncelle (eski client yeni backend'e bağlanamaz)

## 2. Backend

- [ ] `Discord/` içinde `npm ci`, sonra `node server.js` → konsolda `Veri katmanı hazır` ve `VDS Backend Aktif! http://127.0.0.1:3001`
- [ ] Discord'da `/help` yeni komutları gösteriyor: `/zonelog`, `/rivals`, `/weeklyreport`, `/panel`
- [ ] `/bots` bağlı botu listeliyor

## 3. Client ve oturum

- [ ] Client açılıyor, `[LISANS ONAYLANDI]` yazıyor, onaylı cihaz için yeniden onay **istenmiyor**
- [ ] Oyuna giriyor, spawn oluyor; pencerede log akıyor
- [ ] Türkçe karakterli bir grup mesajı hem pencerede hem Discord köprüsünde düzgün görünüyor
- [ ] Ayarlar penceresinden bir değeri değiştir, kaydet, client'ı kapatıp aç: değer duruyor

## 4. Bölge penceresi ve haritası

- [ ] Bölge penceresi → **Harita**: bölgeler oyundaki yerleriyle eşleşiyor, botun noktası doğru yerde
- [ ] Tekerlek yaklaştırıyor, sürükleme kaydırıyor, tıklanan bölge listede seçiliyor

## 5. Savaş

- [ ] Savaş başlayınca zone-war kanalına **bir** mesaj düşüyor (iki bot bağlıysa da bir tane)
- [ ] Penceredeki savaş sayacı oyundaki süreyle aynı
- [ ] Savaş bitince sonuç mesajı geliyor; `/warstats` ve `/leaderboard` bu savaşı sayıyor
- [ ] `/rivals` rakibi ve saati doğru gösteriyor
- [ ] Bölge el değiştirdiyse `/zonelog` satırı ⚔️ işaretiyle duruyor; yeni sahibi oyundakiyle aynı
- [ ] `?zsnip <tag>` → saldırı → `?yes` → sıradaki bölge (zincir testi)

## 6. Üyeler

- [ ] `/gmembers` listeyi topluyor
- [ ] `/activity days:1` günleri doğru hesaplıyor. "Son girişi okunamayan" satırında isim varsa oradaki metni not et: oyunun "Last Active" biçimi beklenenden farklı demektir

## 7. Kesintiler

- [ ] Client'ı kapat: yaklaşık iki dakika sonra bot-commands kanalına uyarı geliyor; açınca "yeniden bağlandı" geliyor
- [ ] Client `client/Watch-RakSAMPClient.ps1` ile açıkken Görev Yöneticisi'nden sonlandır: yaklaşık 10 saniye sonra yeniden açılıyor. Pencereyi normal kapatınca izleme de bitiyor
- [ ] Client oyundayken backend'i kapatıp aç: client kapanmadan yeniden bağlanıyor

## 8. İsteğe bağlı özellikler

- [ ] **Yedek:** `.env` → `BACKUP_HOUR=5`, backend'i yeniden başlat. Bugünkü saat geçtiyse ilk yedek hemen alınır: `Yedek alindi: …`
- [ ] **Haftalık rapor:** `/weeklyreport` önizlemesi doğru görünüyor. İstemiyorsan pazartesiden önce `/weeklyreport state:off`
- [ ] **HTTPS:** README'deki üç adım. Sonra `backend_certificate` değerinin bir hanesini boz: client "sertifika kabul edilmedi" deyip duruyor. Düzeltince bağlanıyor
- [ ] **Panel:** `.env` → `PANEL_URL=http://localhost:3001`, `/panel` → bağlantı açılıyor; aynı bağlantı ikinci kez çalışmıyor; Ayarlar'da bir anahtarı değiştirince `/audit` içinde görünüyor

## Geri dönüş

Yeni tablolar ve sütunlar eski sürümü bozmaz, ama eski client yalnızca eski backend ile çalışır: ikisini birlikte geri al. Veritabanını geri yüklemek gerekirse: [Discord/BACKUP-RESTORE.md](Discord/BACKUP-RESTORE.md).

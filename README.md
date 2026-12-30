# RakSAMP — UIF Grup Botu

[**English**](README_EN.md) | **Türkçe**

RakSAMP, **UIF (United Islands Freeroam)** sunucusu için geliştirilmiş otomatik grup botudur. SA-MP fake client altyapısı üzerine kurulu, Node.js/Discord backend ile entegre çalışır.

**Bot:** `hakixld` — otomatik zone tarama, savaş takibi, grup tag harvest, Discord entegrasyonu.

---

## 🎮 Özellikler

- **Otomatik zone tarama** — flashing zone'ları tek tek teleport + `/gzinfo` ile öğrenir, sahiplik haritasını MySQL'e (`gangs` tablosu) kalıcı yazar. Normal tur bilinmeyen-only, her 4. tur tam kontrol.
- **Grup tag harvest (`?zgrp` / `?tagscan`)** — `/groups` + `/gstats <ID>` zinciri ile eksik kısa tag'leri toplar, DB'ye yazar. Varsayılan **kapalı**; elle tetiklenir.
- **Savaş takibi** — zone war başlangıç/bitiş, `?gzt` eşik geçişli geri sayım (10/3/1 garanti), kill-list textdraw toplama + Discord'a embed.
- **Kill list embed** — kazanıldı/kaybedildi başlığı, kırmızı vs mavi takım + tag'ler, iki hizalı kutu (Name/K/A/D/DMG + Total), ⭐ MVP, 🎯 Top Feeder ve ⚡ First Blood (GZ'deki ilk kill, silah + mesafe).
- **Discord entegrasyonu** — grup chat köprüsü, `/grole` `/grank` interaktif menüler, per-user welcome, admin/war logları, `?post` grup log embed.
- **UIF login fix** — GTA-client formatında dialog submit (BYTE uzunluk), tmp hesaba düşmeden gerçek hesaba giriş.
- **Grup adı öğrenme** — `/stats` → "Group" butonu → ikinci diyalogdan doğru grup adı.
- **Virtual world fix** — spawn menüsü "Freeroam" cevabı GTA-client formatında, bot gerçek freeroam'da spawn olur.
- **Güvenlik komutları** — `?changepass` / `?email` yalnızca PM + yetkili isimlerle, UIF input menüsü otomasyonuyla.
- **Pencere** — canlı log, menü satırında savaş sayacı, zone listesi ve haritası (sahip, yanıp sönen, botun yeri, ?zgo/?zsnip/?za düğmeleri), üye listesi, ışınlanma noktaları ve ayarlar.
- **Savaş geçmişi** — her savaş MySQL'e yazılır; `/warstats`, `/leaderboard` ve savaş başlangıç uyarısı (`/waralert`).
- **Haftalık rapor** — pazartesi 10:00'da savaş sonuçları, en iyi oyuncular, bölgeler ve girmeyen üyeler zone-war kanalına yazılır (`/weeklyreport` ile önizle, aç veya kapat).
- **Bölge geçmişi** — hangi bölge kimden kime geçti (`/zonelog`); grubun bir bölgeyi savaş dışında kaybeder veya kazanırsa zone-war kanalına haber. Tarama yalnızca yanıp sönen bölgeleri okur, bu yüzden saat değişikliğin fark edildiği andır.
- **Takip** — bot iki dakika ses vermezse Discord'a uyarı, üye aktifliği (`/activity`) ve kalıcı komut kaydı (`/audit`).

---

## 🚀 Kurulum

1. **MySQL** — `raksamp` veritabanı oluştur (`Discord/schema.sql`), tablolar otomatik kurulur.
2. **Backend** — `Discord/.env.example` dosyasını `.env` olarak kopyala, gizli değerleri ayarla. `Discord/` klasöründe bir kez `npm ci` çalıştır, sonra `node server.js` ile başlat (Node.js 22 veya üstü). Windows PowerShell "running scripts is disabled" derse `npm.cmd ci` yaz. Bot tokenı ve `RAKSAMP_AES_SECRET` zorunludur; AES anahtarı en az 32 karakter olmalıdır.
3. **Client** — `client/bin/RakSAMPClient.exe` çalıştır:
   - `RakSAMPClient.xml` — sunucu adresi, bot ismi (`hakixld`), `normal_pos` spawn pozisyonu.
   - İlk açılışta konsola `/login <şifre>` yazarak hesaba gir (sunucu oturumu sonra hatırlar).
   - Backend kapalıysa client kendini kapatır.
   - İlk açılışta `%LOCALAPPDATA%\RakSAMP\device.key` oluşur. Bu dosya cihazın kimliğidir: paylaşma. Silinirse cihaz yeniden onay ister.
   - `owner_names` ve `account_admins` ayarları, `?grole`/`?grank`/`?unlink` ve `?changepass`/`?email` için yetkili oyuncu adlarını belirler.
4. **Discord** — `/setup` (TR: `/kurulum`) komutuyla log kanallarını kur. Kanallar otomatik oluşturulmaz; yalnızca bu komutla kurulur. `/setup kapat` (EN: `/setup off`) ile silinir.

İstemci güncelleme ve geri alma yönergesi her release'te bulunur. Release içindeki `Update-RakSAMPClient.ps1`, checksum'ı doğrular ve EXE'yi yedekleyerek günceller (GitHub CLI ile giriş gerekir). Örnek: `./client/Update-RakSAMPClient.ps1 -Project UIF -InstallRoot 'C:\path\to\RakSAMP'`. Gizlilik filtreli hata raporunu elle oluşturmak için [tanılama aracını](client/tests/Create-DiagnosticReport.ps1) kullanın; rapor hiçbir yere gönderilmez, paylaşmadan önce içeriğini inceleyin.

### Client başka bilgisayardaysa

Backend varsayılan olarak yalnızca kendi bilgisayarını dinler (`HOST=127.0.0.1`). Client'lar başka makinedeyse `.env` içinde `HOST=0.0.0.0` yap ve portu güvenlik duvarında yalnızca o adreslere aç. Trafik varsayılan olarak düz HTTP'dir. İnternetten geçiyorsa HTTPS'i aç:

1. `Discord/` içinde `node make-certificate.js <sunucunun IP'si veya adı>` çalıştır. `tls/backend.crt` ve gizli `tls/backend.key` oluşur.
2. Komutun yazdığı `TLS_CERT_FILE` ve `TLS_KEY_FILE` satırlarını `.env` dosyasına ekle, backend'i yeniden başlat.
3. Her client'ın `RakSAMPClient.xml` dosyasında `backend_url="https://<adres>:3001"` ve `backend_certificate="<SHA-256>"` yaz.

Client yalnızca bu sertifikayı kabul eder; başka sertifika görürse cihaz anahtarını ve oturumu göndermeden durur. Let's Encrypt gibi Windows'un tanıdığı bir sertifika kullanıyorsan `backend_certificate` boş kalsın. HTTPS açıkken aynı porta düz HTTP ile bağlanılamaz, yani backend ile aynı bilgisayardaki client da `https://127.0.0.1:3001` kullanır.

### Eski sürümden geçiş

- Backend ve client'ı **birlikte** güncelle: eski client yeni backend'e bağlanamaz (HTTP 426), eski backend'de de yeni client'ın kullandığı adresler yoktur.
- Güncellemeden sonra `Discord/` içinde `npm ci` çalıştır; backend `node server.js` ile başlar.
- Onaylı cihazlar yeniden onay istemez; ilk bağlantıda cihaz anahtarı kaydedilir. Bu yüzden güncellemeden sonra kendi client'larını hemen başlat.
- Yeni tablolar ve kolonlar backend açılışında kendiliğinden eklenir; yine de önce yedek al.

### Web paneli

Savaşlar, oyuncular, üyeler, bölgeler, komut kaydı ve birkaç ayar tarayıcıda. Varsayılan olarak kapalıdır.

1. Yalnızca backend'in bilgisayarında kullanacaksan `.env` içine `PANEL_URL=http://localhost:3001` yaz (HTTPS açıksa `https://localhost:3001`). Dışarıdan açılacaksa önce yukarıdaki gibi HTTPS'i aç, sonra `PANEL_URL=https://<adres>:3001` yaz.
2. Backend'i yeniden başlat, Discord'da `/panel` yaz ve gelen bağlantıyı aç. Bağlantı 5 dakika geçerlidir, bir kez kullanılır.

Yalnızca Sunucuyu Yönet yetkisi olanlar girebilir; yetkisi alınan kişinin oturumu en geç bir dakika içinde kapanır. Oturum 8 saat sürer, backend yeniden başlayınca biter. Girişler ve ayar değişiklikleri `/audit` kaydına yazılır. `make-certificate.js` ile yapılan sertifikada tarayıcı uyarı gösterir; uyarısız kullanım için tanınan bir sertifika (ör. Let's Encrypt) gerekir.

### Otomatik veritabanı yedeği

`.env` içinde `BACKUP_HOUR=5` yazarsan backend her gün o saatte `Discord/backups/` klasörüne yedek alır, 14 günden eskileri siler. Alamazsa log kanalına bir kez haber verir ve saatte bir yeniden dener. Ayrıntı ve geri yükleme: [BACKUP-RESTORE.md](Discord/BACKUP-RESTORE.md).

### Çökünce kendiliğinden yeniden başlatma

- **Client:** exe'yi açmak yerine `client/Watch-RakSAMPClient.ps1` dosyasını çalıştır (sağ tık → PowerShell ile çalıştır). Client çökerse, iki dakika donarsa veya backend'e ulaşamazsa yeniden başlatır; arada 10 saniyeden 5 dakikaya kadar artan süre bekler.
- **Backend:** `Discord/` içinde `node server.js` yerine `node supervise.js`.
- Client penceresini kapatırsan izleme de biter. Betiğin penceresinde `Ctrl+C` yalnızca izlemeyi bitirir, client açık kalır. Görev Yöneticisi'nden sonlandırmak çökme sayılır ve client yeniden açılır.
- Üst üste 10 hızlı çökmede betik vazgeçer. Cihaz onayı, güncelleme veya ayar hatası gerekiyorsa beklemeden durur; nedenini `client/bin/logs/watch.log` dosyasına yazar.
- Betik `client/bin/logs` içindeki en yeni 10 çökme dosyasını (`.dmp`) tutar, eskilerini siler (`-KeepDumps 0` hepsini tutar).
- Windows'a hiçbir şey kaydedilmez. Oturum açılınca başlasın istersen betiğin kısayolunu `shell:startup` klasörüne koy.

MySQL yedekleme ve geri yükleme komutları için [`Discord/BACKUP-RESTORE.md`](Discord/BACKUP-RESTORE.md) yönergesine bakın.

---

## ⌨️ Oyun İçi Komutlar (grup chat)

Tüm komutlar grup chat'ine `?` önekiyle yazılır. `!` önekli mesajlar Discord'a iletilir.

### Genel
| Komut | Açıklama |
|-------|----------|
| `?help` | Komut listesi |
| `?test` | Bot çalışıyor mu kontrol |
| `?info` | Bot sürüm bilgisi |
| `?disc` | Discord sunucu linki |
| `?tr` / `?en` | Bot dili Türkçe/İngilizce |
| `?m` | Test mesajı |

### Oyuncu / İstatistik
| Komut | Açıklama |
|-------|----------|
| `?ping` | Ping kontrol |
| `?w` | War help (Discord @here, 3 dk cooldown, dile göre metin) |
| `?pl [id]` | Oyuncu istatistiği (packetloss/FPS/ping) |
| `?gst` | Bulunulan zone + aktif oyuncu sayısı |
| `?gstats [id]` | Grup istatistikleri (Discord'a gönderir) |
| `?astats <id>` | Account istatistikleri |
| `?alog <id>` | Admin log özeti |
| `?az` | Serbest zone bilgisi |

### Zone / Tarama
| Komut | Açıklama |
|-------|----------|
| `?zlist` / `?zwho` | Bulunulan zone bilgisi (/gzinfo) |
| `?zscan on/off` | Otomatik zone tarama aç/kapa |
| `?zgo <#N\|tag\|isim>` | Zone'a ışınlan, 40 sn bekle, geri dön |
| `?za` / `?zattack` | Zone saldırısı (/gz) |
| `?zsnip [zone]` | Zone sniper (savaş bitince /gz, Co-Leader yetki). Yeni hedef verilirse eski zincir iptal olur |
| `?zf` | Flashing zone dağılımı + bilinmeyenleri tara |

### Grup / Tag
| Komut | Açıklama |
|-------|----------|
| `?zgrp` | Grup tag harvest (manuel tarama) |
| `?tagscan` | `?zgrp` alias |
| `?tag <isim> <tag>` | Grup tag'ini elle kaydet (yerel + DB) |
| `?gname` | Grup adını yeniden öğren |
| `?grole <isim> <memb\|co>` | Oyun içi rol değiştirme (Member/Co-Leader) |
| `?grank <isim> <rank>` | Oyun içi rank değiştirme |

### Savaş
| Komut | Açıklama |
|-------|----------|
| `?gzt on/off/time` | Savaş geri sayım duyuruları (eşik geçişli) |
| `?gz` / `?gz2` | Savaşa katıl / yedek çağır |
| `?post [neden]` | Son grup aksiyonunu Discord embed olarak logla (30 sn gerekçe penceresi) |

### Güvenlik (yalnızca PM + `account_admins` listesindeki isimler)
| Komut | Açıklama |
|-------|----------|
| `?changepass` | UIF şifre değiştirme (input menüsü otomasyonu, `/r` ile onay) |
| `?email` | UIF e-posta değiştirme |

### Ayarlar
| Komut | Açıklama |
|-------|----------|
| `?greet on/off` | Welcome mesajları |
| `?welcomemsg <isim> <mesaj>` | Per-user welcome mesajı (kişi bazlı) |
| `?gm <mesaj>` | Global welcome mesajı alias |
| `?discordchat on/off` | Discord grup chat köprüsü |
| `?guildid <id>` | HWID'i Discord sunucusuna bağla |
| `?unlink` | Discord bağlantısını kaldır (bot/konsol veya grup lider kadrosu); oyun grubundan çıkmaz |

---

## 🤖 Discord Slash Komutları

`/grole`, `/grank`, `/gkick` ve `/ginv` komutlarının durumları aynı yanıtta güncellenir:
**Bekliyor → İletildi → İşleniyor → Tamamlandı / Başarısız / Sonuç alınamadı**.
Tamamlandı yalnızca botun doğru hedef üzerindeki işlemi oyun sistem mesajıyla doğrulandığında gösterilir.
Davet için doğrulanan sonuç davetin gönderilmesidir; oyuncunun kabul etmesi değildir.
İstemci başka bir grup işlemiyle meşgulse yeni işlem reddedilir. Üye/rol bulunamadığında neden gösterilir.
İstemci sonucu 60 saniye, backend toplam 120 saniye bekler. Sonuç alınamazsa işlem uygulanmış olabilir;
yeniden denemeden önce oyundaki durumu kontrol et. Süresi dolmuş kuyruk komutları sonradan çalıştırılmaz.
Bu özellik için güncel backend ve yeniden derlenmiş istemci birlikte kullanılmalıdır.

Kill listler botun HWID'si, kendi grubu, iki takım, zone ve savaş kimliğiyle gönderilir.
Takım adları savaş başlangıcından sabitlenir; sonraki savaş/grup değişikliği sonucu yeniden adlandıramaz.
Sonucu belirsiz, eski skor tablosu içeren veya yanlış gruba eşleşen kayıtlar gönderilmez.
Birden fazla Discord sunucusunda kayıtlı aynı eski HWID belirsiz sayılır; bot adına özel HWID kullanılmalıdır.
Bu doğrulama için iki botun da güncel istemciyi ve backend'i birlikte kullanması gerekir.
`?tr` / `?en` kaydı başarısız olursa yerel seçim korunur ve backend kaydı yeniden denenir.

Discord bağlantısını kaldırmak için `/unlink [hwid]` veya oyun içinde `?unlink` kullanılır.
Oyun komutu bot/konsol ve grup lider kadrosuyla sınırlıdır; gruptan ayrılmadan yalnızca Discord'u ayırır.
Oyuncuların yetkisi her `?unlink` isteğinde güncel `/gmembers` listesinden doğrulanır
(Role: Leader/Co-Leader/Owner); eski üye önbelleği karar vermez. Liste okunamazsa
izin reddi yerine doğrulama hatası gösterilir. Oyuncunun adı veya botun grubu değişirse istek iptal edilir.
Botun kendi grup çıkışı/atılması veya grup silinmesi sistem mesajıyla doğrulanınca bağlantı otomatik kaldırılır.
Diğer üyelerin çıkışı bağlantıyı etkilemez. `/gleave` gönderilince ilgili onay diyaloğu otomatik olarak
**0 = Yes** ile yanıtlanır (**1 = No**); unlink için gerçek çıkış bildirimi beklenir.
Backend erişilemiyorsa unlink 5 saniyede bir yeniden denenir; bu sırada köprü durdurulur.

Komut adları sunucu diline göre lokalize edilir (EN taban, TR lokalizasyon).

| Komut (EN / TR) | Açıklama |
|-------|----------|
| `/link <hwid>` | HWID'i Discord sunucusuna bağla (yönetici) |
| `/unlink [hwid]` | Discord bağlantısını kaldır (yönetici; tek bot varsa HWID gerekmez) |
| `/setup` / `/kurulum` | Kanalları oluştur (boş) / sil (`kapat`) (yönetici) |
| `/setchannel` / `/kanalayarla` | Kanal ataması: war, gstats, group-chat, zone-war, backup, group-log, bot-commands; HWID/lisans logu yalnızca merkez sunucudaki sabit kanaldadır |
| `/help` / `/yardim` | Komut listesi; `paylas:true` ile listeyi bot-komut kanalına bırakır |
| `/gstats [group_id]` | Grup istatistikleri (oyundan çeker, ephemeral döner) |
| `/stats [id]` | Grup/oyuncu istatistikleri (boş = kendi) |
| `/astats <account_id>` | Hesap istatistikleri |
| `/admins` | Online admin listesi |
| `/alog <oyuncu\|id>` | Admin ceza geçmişi (ban/mute/kick) |
| `/glog <oyuncu\|id>` | Grup rol/rank değişiklik geçmişi |
| `/oyuncu <isim\|id>` | Cache'deki packetloss/FPS/ping değerleri (yaş damgalı) |
| `/bolge <grup\|tag>` | Grubun tag'i + sahip olduğu zone'lar (DB `gangs`) |
| `/botdurum` | Bot kaydı: grup adı + zscan/gzt/zgrp durumu (DB `bots`) |
| `/send <komut>` | Oyun içine serbest komut/mesaj gönder (yönetici) |
| `/pm <oyuncu> <mesaj>` / `/mesaj` | Oyuncuya özel mesaj; yanıt ephemeral döner |
| `/duyuru <mesaj>` | Grup chatine duyuru at (oyun içi kalır, köprü kanalına gitmez) |
| `/backup <grup> [mesaj]` | Acil durum çağrısı (@here) |
| `/zonewar ...` | Manuel ZONE WAR bildirimi |
| `/grole [name] [role]` | Üyeye rol ver (Member/Co-Leader) — interaktif üye/rol menüsü |
| `/grank [name] [rank]` | Üyeye rank ver — interaktif üye/rank menüsü |
| `/gkick [name] [reason]` | Üyeyi kickle — sebep modalı + sayfalı liste + dialog otomasyonu |
| `/ginv <id>` | Gruba oyuncu davet et (`/ginvite id`) |
| `/gmembers` | Üye listesi + VIP harvest → Google Sheets roster |
| `/dil <tr\|en>` | Bot dili (embed + oyun içi duyurular; client 2 sn'de senkronlar) |
| `/kopru [on\|off]` | Discord ↔ oyun grup chat köprüsü |
| `/zscan [on\|off\|sn]` | Otomatik zone tarama (`sn` = tek seferlik tam doğrulama) |
| `/gzt [on\|off\|time]` | Zone savaşı geri sayım duyuruları |
| `/gname` | Grup adını yeniden öğren |
| `/setallowedrole [rol]` | Grup komutları için izinli rol (boş = yalnızca yöneticiler) |
| `/warstats [gun] [oyuncu]` / `/savasgecmisi` | Kayıtlı savaşlar: sonuç, skor, oyuncu toplamları |
| `/leaderboard [gun] [olcut]` / `/siralama` | Üyeleri savaş sonuçlarına göre sıralar |
| `/weeklyreport [durum]` / `/haftalikrapor` | Son 7 günün özeti; pazartesi raporunu açar veya kapatır (yönetici) |
| `/zonelog [gun] [bolge] [grup]` / `/bolgegecmisi` | El değiştiren bölgeler, bir bölgenin son bilinen sahibi |
| `/rivals [gun] [grup]` / `/rakipler` | Rakip gruplara göre kazanma oranı; savaşların yoğun saat, gün ve bölgeleri |
| `/waralert [durum] [rol]` / `/savasuyari` | Savaş başlayınca zone-war kanalına atılan mesaj; kapalıyken bölge kaybı haberi de gelmez (yönetici) |
| `/activity [gun]` / `/aktiflik` | Uzun süredir oyuna girmeyen üyeler (son `/gmembers` listesinden; izinli rol veya yönetici) |
| `/bots [sec]` / `/botlar` | Bağlı botlar; komutları alacak botu seçer (izinli rol veya yönetici) |
| `/panel` | Web paneline tek kullanımlık giriş bağlantısı (yönetici) |
| `/audit` / `/denetim` | Kim hangi komutu kullandı, sonucu ne oldu; 90 gün saklanır (yönetici) |
| `/remote` / `/uzaktan` | Client durumu, son loglar ve bağlantı ayarları (yönetici) |

---

## 🗄️ Veritabanı (MySQL `raksamp`)

| Tablo | Açıklama |
|-------|----------|
| `gangs` | Grup adı (PK), tag, zones JSON — kalıcı zone sahiplik haritası |
| `bots` | Bot başına ayarlar: group_name, zscan/gzt/zgrp on-off |
| `licenses` | HWID lisansları + welcome mesajı/enabled |
| `welcome_per_user` | Kişi bazlı welcome mesajları (hwid + isim) |
| `guilds` | Discord sunucusu ayarları (kanallar, allowed_role_id, lang) |
| `players` | Oyuncu istatistik cache (packetloss/FPS/ping) |
| `admin_logs` | Admin eylem logları |
| `group_logs` | Grup rol değişikliği logları |
| `roster_messages` | `/gmembers` bitiminde kanala atılan/düzenlenen roster link mesajı |
| `war_results` / `war_player_stats` | Savaş geçmişi ve oyuncu başına K/A/D/DMG |
| `group_members` | Son üye listesi (`/activity` buradan okur) |
| `command_audit` | Discord komut kaydı (90 gün) |

---

## 📁 Proje Yapısı

```
client/           C++ client (RakSAMPClient.exe + XML config)
  src/            netrpc.cpp, Security.cpp, cmds.cpp, main.cpp...
  bin/            RakSAMPClient.exe, RakSAMPClient.xml, group_colors.txt
raknet/           RakNet + SA-MP RPC katmanı (SAMPRPC.cpp)
Discord/          Node.js backend (server.js, db.js, commands/, models/)
CHANGELOG.md      Sürüm geçmişi (Türkçe + English)
```

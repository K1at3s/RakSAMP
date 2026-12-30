const { language } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const Guild = require('../models').Guild;

// Komut listesinin TEK kaynagi (embed alanlari). TR + EN.
// /yardim paylas:true -> liste, /kurulum'un actigi bot-komut kanalina da birakilir.
function buildEmbed(isTr) {
    const field = (name, lines) => ({ name, value: lines.join('\n'), inline: false });
    return new EmbedBuilder()
        .setTitle(isTr ? '🤖 RakSAMP Bot Komutlari' : '🤖 RakSAMP Bot Commands')
        .setColor(0x00AEFF)
        .addFields(
            field(isTr ? '👥 Grup Yonetimi' : '👥 Group Management', [
                '`/grole [name] [role]` — ' + (isTr ? 'üye rolünü değiştir (Üye/Yardımcı Lider)' : 'change a member role (Member/Co-Leader)'),
                '`/grank [name] [rank]` — ' + (isTr ? 'üye rütbesini değiştir (boş = menüden seç)' : 'change a member rank (blank = pick from menu)'),
                '`/gkick [name] [reason]` — ' + (isTr ? 'üyeyi gruptan at (boş = menüden seç)' : 'kick a member (blank = pick from menu)'),
                '`/ginv <id>` — ' + (isTr ? 'oyuncu davet et (/ginvite)' : 'invite a player (/ginvite)'),
                '`/gmembers` — ' + (isTr ? 'üye listesi + VIP bilgileri → Google Sheets üye tablosu' : 'member list + VIP harvest → Google Sheets roster')
            ]),
            field(isTr ? '📊 Bilgi / Sorgu' : '📊 Info / Lookup', [
                '`/stats [id]` — ' + (isTr ? 'grup/oyuncu istatistigi (bos = kendi)' : 'group/player stats (blank = own)'),
                '`/astats <account_id>` — ' + (isTr ? 'hesap istatistigi' : 'account stats'),
                '`/gstats [group_id]` — ' + (isTr ? 'grup istatistigi (gstats kanalina da duser)' : 'group stats (also posted to the gstats channel)'),
                '`/admins` — ' + (isTr ? 'çevrimiçi yönetici listesi' : 'online admin list'),
                (isTr ? '`/oyuncu <isim|id>` — ' : '`/player <player>` — ') + (isTr ? 'kayıtlı oyuncu bilgileri (paket kaybı/FPS/gecikme)' : 'player cache (packetloss/FPS/ping)'),
                (isTr ? '`/bolge <grup|tag>` — ' : '`/zone <group>` — ') + (isTr ? 'grubun tag + sahip oldugu zone listesi' : 'group tag + owned zones'),
                (isTr ? '`/bolgegecmisi [gun] [bolge] [grup]` — ' : '`/zonelog [days] [zone] [group]` — ') + (isTr ? 'el değiştiren bölgeler' : 'zones that changed hands'),
                (isTr ? '`/botdurum` — ' : '`/botstatus` — ') + (isTr ? 'bot kaydi: grup adi + zscan/gzt/zgrp durumu' : 'bot record: group name + zscan/gzt/zgrp state'),
                '`/alog <oyuncu|id>` — ' + (isTr ? 'admin ceza gecmisi (ban/mute/kick)' : 'admin punishment history'),
                '`/glog <oyuncu|id>` — ' + (isTr ? 'grup rol/rank degisiklik gecmisi' : 'group role/rank change history')
            ]),            field(isTr ? '✉️ Mesaj & Cagri' : '✉️ Message & Call', [
                '`/send <komut>` — ' + (isTr ? 'oyun icine serbest komut/mesaj' : 'free-form command/message to the game'),
                '`/pm <oyuncu> <mesaj>` — ' + (isTr ? 'oyuncuya ozel mesaj (yanit burada doner)' : 'private message to a player (reply shows here)'),
                (isTr ? '`/duyuru <mesaj>` — ' : '`/announce <message>` — ') + (isTr ? 'grup chatine duyuru at (oyun ici)' : 'broadcast to the group chat (in-game)'),
                '`/backup [grup] [mesaj]` — ' + (isTr ? 'acil destek cagrisi (@here)' : 'urgent backup call (@here)'),
                '`/zonewar ...` — ' + (isTr ? 'elle bölge savaşı bildirimi' : 'manual ZONE WAR notification')
            ]),
            field(isTr ? '🏆 Savaş & Takip' : '🏆 Wars & Tracking', [
                (isTr ? '`/savasgecmisi [gun] [oyuncu]` — ' : '`/warstats [days] [player]` — ') + (isTr ? 'kayıtlı savaşlar, kazanma oranı' : 'recorded wars, win rate'),
                (isTr ? '`/rakipler [gun] [grup]` — ' : '`/rivals [days] [group]` — ') + (isTr ? 'rakiplere göre sonuçlar, yoğun saatler' : 'results per enemy group, busiest hours'),
                (isTr ? '`/siralama [gun] [olcut]` — ' : '`/leaderboard [days] [sort]` — ') + (isTr ? 'savaşlarda en iyi oyuncular' : 'best players in wars'),
                '`/panel` — ' + (isTr ? 'web paneline giriş bağlantısı (yönetici)' : 'link to the web panel (manager)'),
                (isTr ? '`/haftalikrapor [durum]` — ' : '`/weeklyreport [state]` — ') + (isTr ? 'son 7 günün özeti; pazartesi raporu' : 'last 7 days; the Monday report'),
                (isTr ? '`/savasuyari [durum] [rol]` — ' : '`/waralert [state] [role]` — ') + (isTr ? 'savaş başlayınca kanala mesaj' : 'message when a war starts'),
                (isTr ? '`/aktiflik [gun]` — ' : '`/activity [days]` — ') + (isTr ? 'uzun süredir girmeyen üyeler' : 'members who stopped playing'),
                (isTr ? '`/botlar [sec]` — ' : '`/bots [select]` — ') + (isTr ? 'bağlı botlar, komutları alacak bot' : 'linked bots and which one gets commands'),
                (isTr ? '`/denetim [kisi]` — ' : '`/audit [user]` — ') + (isTr ? 'komut kaydı (yöneticiler)' : 'command log (managers)')
            ]),
            field(isTr ? '⚙️ Ayarlar' : '⚙️ Settings', [
                (isTr ? '`/dil <tr|en>` — ' : '`/lang <tr|en>` — ') + (isTr ? 'bot dili (duyurular + embedler)' : 'bot language (announcements + embeds)'),
                (isTr ? '`/kopru [on|off]` — ' : '`/bridge [on|off]` — ') + (isTr ? 'Discord grup chat koprusu (bos = durumu goster)' : 'Discord group-chat bridge (blank = show state)'),
                '`/zscan [on|off|sn]` — ' + (isTr ? 'otomatik zone tarama (sn = tek seferlik tam dogrulama)' : 'automatic zone scan (sn = one-shot full verify)'),
                '`/gzt [on|off|time]` — ' + (isTr ? 'savas geri sayim duyurulari' : 'war countdown announcements'),
                '`/gname` — ' + (isTr ? 'grup adini yeniden ogren' : 're-learn the group name'),
                '`/setallowedrole [rol]` — ' + (isTr ? 'grup komutlari icin izinli rol (bos = yalniz yoneticiler, @everyone = herkes)' : 'allowed role for group commands (blank = managers only, @everyone = all)'),
                '`/setchannel <tur> <kanal>` — ' + (isTr ? 'kanal atamasi' : 'channel assignment'),
                '`/setup [kapat]` — ' + (isTr ? 'kanallari olustur / sil' : 'create / delete channels'),
                (isTr ? '`/uzaktan durum|kayit|ayar` — ' : '`/remote status|logs|settings` — ') + (isTr ? 'istemcinin durumu, son loglari, nick/sunucu ayari' : 'client status, recent logs, nick/server settings'),
                '`/link <hwid>` — ' + (isTr ? 'HWID bagla' : 'link a HWID') + ' | `/unlink <hwid>` — ' + (isTr ? 'kaldir' : 'unlink')
            ]),
            field(isTr ? '🎮 Oyun Ici (grup chat)' : '\uD83C\uDFAE In-Game (group chat)', [
                '`?help` — ' + (isTr ? 'oyun ici komut listesi' : 'in-game command list'),
                '`?w` — ' + (isTr ? 'savaş desteği (Discord @here, 3 dk bekleme)' : 'war help (Discord @here, 3 min cooldown)'),
                '`?ping` `?pl [id]` `?gst` `?az` — ' + (isTr ? 'gecikme / paket kaybı / bölge / boş bölge' : 'ping / packetloss / zone / free zone'),
                '`?zscan` `?gzt` `?zgo` `?zf` `?zsnip` `?za` — ' + (isTr ? 'tarama ve zone savasi' : 'scan and zone war'),
                '`?greet` `?welcomemsg` `?gm` `?discordchat` `?guildid` — ' + (isTr ? 'ayarlar' : 'settings'),
                '`!<mesaj>` — ' + (isTr ? 'grup chatinden Discord kanalina mesaj' : 'message from the group chat to Discord')
            ])
        )
        .setFooter({ text: isTr ? 'Grup komutlari icin izinli rol: /setallowedrole' : 'Allowed role for group commands: /setallowedrole' })
        .setTimestamp();
}

module.exports = {
    data: new SlashCommandBuilder()
        .setName('help')
        .setNameLocalizations({ tr: 'yardim', 'en-US': 'help' })
        .setDescription('Shows the command list')
        .setDescriptionLocalizations({ tr: 'Komut listesini gösterir', 'en-US': 'Shows the command list' })
        .addBooleanOption(o => o
            .setName('share')
            .setNameLocalizations({ tr: 'paylas', 'en-US': 'share' })
            .setDescription('Also post the list to the bot-commands channel (default: no)')
            .setDescriptionLocalizations({ tr: 'Listeyi bot-komut kanalına da gönder (varsayılan: hayır)', 'en-US': 'Also post the list to the bot-commands channel (default: no)' })
            .setRequired(false)),
    async execute(interaction) {
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        const isTr = language(guild, interaction) === 'tr';
        const embed = buildEmbed(isTr);
        const share = interaction.options.getBoolean('share') || false;

        if (share) {
            const channelId = guild ? guild.botCommandsChannelId : null;
            if (!channelId) {
                return interaction.reply({
                    content: isTr
                        ? '⚠️ Bot komut kanalı ayarlı değil. `/kanalayarla bot-commands <kanal>` ile ayarla veya `/kurulum` çalıştır.'
                        : '⚠️ No bot-commands channel configured. Set it with `/setchannel bot-commands <channel>` or run `/setup`.',
                    ephemeral: true
                });
            }
            const channel = await interaction.client.channels.fetch(channelId).catch(() => null);
            if (!channel || !channel.send) {
                return interaction.reply({ content: isTr ? '❌ Bot komut kanalı bulunamadı.' : '❌ Bot-commands channel not found.', ephemeral: true });
            }
            await channel.send({ embeds: [embed] });
            return interaction.reply({
                content: isTr ? '✅ Komut listesi kanala gönderildi: <#' + channel.id + '>' : '✅ Command list posted to <#' + channel.id + '>.',
                ephemeral: true
            });
        }

        await interaction.reply({ embeds: [embed], ephemeral: true });
    }
};
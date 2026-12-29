const { interactionTranslator, translator } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits, EmbedBuilder, AttachmentBuilder } = require('discord.js');
const Guild = require('../models').Guild;
const { queueCommand } = require('../utils/commandOutbox');
const { isOnline, replyOffline } = require('../utils/clientPresence');
const { setPendingInteraction, getPendingInteraction, removePendingInteraction } = require('../utils/pendingReplies');
const { getLinkedHwid } = require('../utils/permissions');

const ANSWER_TIMEOUT_MS = 30000;

// The client answers with POST /api/bot/report; data is a JSON string.
function buildRemoteReport(guild, kind, ok, data) {
    const T = translator(guild);
    if (!ok) return { content: T('❌ İstemci isteği uygulamadı: ', '❌ The client did not apply the request: ') + data.slice(0, 200) };
    let value;
    try { value = JSON.parse(data); } catch { return { content: T('❌ İstemciden okunamayan yanıt geldi.', '❌ The client sent an unreadable answer.') }; }
    if (kind === 'logs') {
        const lines = Array.isArray(value) ? value.map(String) : [];
        if (!lines.length) return { content: T('Bugün için log yok.', 'There is no log for today.') };
        return {
            content: T(`📄 Son ${lines.length} log satırı.`, `📄 Last ${lines.length} log lines.`),
            files: [new AttachmentBuilder(Buffer.from(lines.join('\n'), 'utf8'), { name: 'raksamp-log.txt' })]
        };
    }
    const rows = kind === 'status'
        ? [['Nick', value.nickname], [T('Otomasyon', 'Automation'), value.automation], ['Backend', value.backend]]
        : [['Nick', value.nickname], [T('Sunucu', 'Server'), `${value.server}:${value.port}`], ['Backend URL', value.backendUrl]];
    const embed = new EmbedBuilder()
        .setTitle(kind === 'status' ? T('🖥️ İstemci Durumu', '🖥️ Client Status') : T('⚙️ İstemci Ayarları', '⚙️ Client Settings'))
        .setColor(0x3498DB)
        .setTimestamp()
        .addFields(rows.map(([name, text]) => ({ name, value: `\`${String(text ?? '-').replace(/`/g, "'").slice(0, 1000) || '-'}\`` })));
    if (kind === 'settings') embed.setFooter({ text: T('Değişiklikler yeniden bağlanınca geçerli olur. Nick değişirse HWID de değişir.', 'Changes apply after reconnecting. Changing the nick also changes the HWID.') });
    return { content: '', embeds: [embed] };
}

module.exports = {
    buildRemoteReport,
    data: new SlashCommandBuilder()
        .setName('remote')
        .setNameLocalizations({ tr: 'uzaktan', 'en-US': 'remote' })
        .setDescription('Shows or changes the state of the linked client')
        .setDescriptionLocalizations({ tr: 'Bağlı istemcinin durumunu gösterir veya ayarını değiştirir', 'en-US': 'Shows or changes the state of the linked client' })
        .addSubcommand(s => s.setName('status').setNameLocalizations({ tr: 'durum', 'en-US': 'status' })
            .setDescription('Automation, queue and backend state').setDescriptionLocalizations({ tr: 'Otomasyon, kuyruk ve backend durumu', 'en-US': 'Automation, queue and backend state' }))
        .addSubcommand(s => s.setName('logs').setNameLocalizations({ tr: 'kayit', 'en-US': 'logs' })
            .setDescription('Last 50 log lines as a file').setDescriptionLocalizations({ tr: 'Son 50 log satırını dosya olarak verir', 'en-US': 'Last 50 log lines as a file' }))
        .addSubcommand(s => s.setName('settings').setNameLocalizations({ tr: 'ayar', 'en-US': 'settings' })
            .setDescription('Shows the settings; fill in a field to change it').setDescriptionLocalizations({ tr: 'Ayarları gösterir; doldurulan alan değiştirilir', 'en-US': 'Shows the settings; fill in a field to change it' })
            .addStringOption(o => o.setName('nickname').setNameLocalizations({ tr: 'nick', 'en-US': 'nickname' }).setMinLength(3).setMaxLength(19)
                .setDescription('New nickname (also changes the HWID)').setDescriptionLocalizations({ tr: 'Yeni nick (HWID de değişir)', 'en-US': 'New nickname (also changes the HWID)' }))
            .addStringOption(o => o.setName('server').setNameLocalizations({ tr: 'sunucu', 'en-US': 'server' }).setMaxLength(200)
                .setDescription('New game server address').setDescriptionLocalizations({ tr: 'Yeni oyun sunucusu adresi', 'en-US': 'New game server address' }))
            .addIntegerOption(o => o.setName('port').setNameLocalizations({ tr: 'port', 'en-US': 'port' }).setMinValue(1).setMaxValue(65535)
                .setDescription('New game server port').setDescriptionLocalizations({ tr: 'Yeni oyun sunucusu portu', 'en-US': 'New game server port' })))
        .setDefaultMemberPermissions(PermissionFlagsBits.Administrator),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        // Logs can contain private chat, so /setallowedrole is not enough here.
        if (!interaction.memberPermissions?.has(PermissionFlagsBits.Administrator)) {
            return interaction.reply({ content: T('❌ Bu komutu yalnızca yöneticiler kullanabilir.', '❌ Only administrators can use this command.'), ephemeral: true });
        }
        const hwid = getLinkedHwid(guild);
        if (!hwid) return interaction.reply({ content: T('❌ Bağlı RakSAMP istemcisi yok.', '❌ No linked RakSAMP client.'), ephemeral: true });
        if (!isOnline(hwid)) return replyOffline(interaction, guild);

        const action = interaction.options.getSubcommand();
        const changes = {};
        if (action === 'settings') {
            for (const name of ['nickname', 'server']) if (interaction.options.getString(name)) changes[name] = interaction.options.getString(name).trim();
            if (interaction.options.getInteger('port')) changes.port = interaction.options.getInteger('port');
        }
        await interaction.deferReply({ ephemeral: true });
        interaction.remoteHwid = hwid;
        setPendingInteraction(interaction.id, interaction);
        const command = { requesterId: interaction.id, expiresAt: Date.now() + ANSWER_TIMEOUT_MS };
        if (Object.keys(changes).length) queueCommand(hwid, { ...command, type: 'set_settings', json: JSON.stringify(changes) });
        else queueCommand(hwid, { ...command, type: `get_${action}` });
        setTimeout(() => {
            if (getPendingInteraction(interaction.id) !== interaction) return;
            removePendingInteraction(interaction.id);
            interaction.editReply(T('⌛ İstemci 30 saniye içinde yanıt vermedi.', '⌛ The client did not answer within 30 seconds.')).catch(() => {});
        }, ANSWER_TIMEOUT_MS).unref();
    }
};

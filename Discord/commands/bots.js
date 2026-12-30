const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { hasGroupPermission, getLinkedHwid } = require('../utils/permissions');
const { isOnline, lastPoll } = require('../utils/clientPresence');
const { maskHwid } = require('../utils/clientAuth');

// /bots [sec] — sunucuya bagli botlar; komutlarin hangisine gidecegi buradan secilir.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('bots')
        .setNameLocalizations({ tr: 'botlar', 'en-US': 'bots' })
        .setDescription('Lists the linked bots and selects the one that receives commands')
        .setDescriptionLocalizations({ tr: 'Bağlı botları listeler ve komutları alacak botu seçer', 'en-US': 'Lists the linked bots and selects the one that receives commands' })
        .addIntegerOption(o => o.setName('select').setNameLocalizations({ tr: 'sec', 'en-US': 'select' }).setMinValue(0).setMaxValue(50)
            .setDescription('Number from the list (0 = choose automatically)').setDescriptionLocalizations({ tr: 'Listedeki numara (0 = otomatik seç)', 'en-US': 'Number from the list (0 = choose automatically)' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        if (!hasGroupPermission(interaction, guild)) {
            return interaction.reply({ content: T('❌ Bu komutu kullanmaya yetkin yok.', '❌ You do not have permission to use this command.'), ephemeral: true });
        }
        const linked = guild?.linkedHwids || [];
        if (!linked.length) return interaction.reply({ content: T('❌ Bağlı RakSAMP istemcisi yok.', '❌ No linked RakSAMP client.'), ephemeral: true });
        const select = interaction.options.getInteger('select');
        if (select > linked.length) return interaction.reply({ content: T(`❌ Listede ${linked.length} bot var.`, `❌ There are ${linked.length} bots in the list.`), ephemeral: true });
        await interaction.deferReply({ ephemeral: true });
        if (select !== null) {
            guild.activeHwid = select ? linked[select - 1] : null;
            await guild.save();
        }
        const rows = await db.execute(`SELECT name, hwid FROM bots WHERE hwid IN (${linked.map(() => '?').join(',')}) ORDER BY updated_at`, linked);
        const names = new Map(rows.map(row => [row.hwid, row.name]));
        const target = getLinkedHwid(guild);
        const lines = linked.map((hwid, i) => {
            const seen = lastPoll.get(hwid);
            const state = isOnline(hwid) ? T('🟢 açık', '🟢 online') : `🔴 ${T('kapalı', 'offline')}${seen ? ` (<t:${Math.floor(seen / 1000)}:R>)` : ''}`;
            return `**${i + 1}.** ${names.get(hwid) || maskHwid(hwid)} — ${state}${hwid === target ? T(' ← komutlar buna gider', ' ← receives commands') : ''}`;
        });
        return interaction.editReply({ embeds: [new EmbedBuilder()
            .setTitle(T('🤖 Bağlı Botlar', '🤖 Linked Bots'))
            .setDescription(lines.join('\n').slice(0, 4000))
            .setColor(0x3498DB)
            .setFooter({ text: linked.includes(guild.activeHwid) ? T('Seçim: elle (/botlar sec:0 = otomatik)', 'Selection: manual (/bots select:0 = automatic)') : T('Seçim: otomatik (açık olan ilk bot)', 'Selection: automatic (first online bot)') })] });
    }
};

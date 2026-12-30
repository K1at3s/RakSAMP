const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { hasGroupPermission } = require('../utils/permissions');
const { readRoster, DAY } = require('../utils/memberActivity');
const { playerTotals } = require('../utils/warHistory');

// /activity [gun] — en az N gundur oyuna girmeyen uyeler + son 30 gunde katildiklari savas sayisi.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('activity')
        .setNameLocalizations({ tr: 'aktiflik', 'en-US': 'activity' })
        .setDescription('Lists the members who have not been in game lately')
        .setDescriptionLocalizations({ tr: 'Uzun süredir oyuna girmeyen üyeleri listeler', 'en-US': 'Lists the members who have not been in game lately' })
        .addIntegerOption(o => o.setName('days').setNameLocalizations({ tr: 'gun', 'en-US': 'days' }).setMinValue(1).setMaxValue(365)
            .setDescription('Inactive for at least this many days (default: 7)').setDescriptionLocalizations({ tr: 'En az kaç gündür girmeyenler (varsayılan: 7)', 'en-US': 'Inactive for at least this many days (default: 7)' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        if (!hasGroupPermission(interaction, guild)) {
            return interaction.reply({ content: T('❌ Bu komutu kullanmaya yetkin yok.', '❌ You do not have permission to use this command.'), ephemeral: true });
        }
        const days = interaction.options.getInteger('days') || 7;
        await interaction.deferReply({ ephemeral: true });
        const members = await readRoster(db, interaction.guildId);
        if (!members.length) {
            return interaction.editReply({ content: T('ℹ️ Kayıtlı üye listesi yok. Önce `/gmembers` çalıştır.', 'ℹ️ There is no saved member list. Run `/gmembers` first.') });
        }
        const now = Date.now();
        const wars = new Map((await playerTotals(db, interaction.guildId, 30, { sort: 'wars', limit: 500 })).map(row => [row.player.toLowerCase(), row.wars]));
        const idle = member => Math.floor((now - new Date(member.last_active_at)) / DAY);
        const inactive = members.filter(member => member.last_active_at && idle(member) >= days);
        const unknown = members.filter(member => !member.last_active_at);
        const readAt = Math.floor(Math.max(...members.map(member => +new Date(member.updated_at))) / 1000);
        const lines = inactive.map(member =>
            `• **${member.name}** (${member.rank_name || '?'}) — ${idle(member)} ${T('gün', 'days')} · ${wars.get(member.name.toLowerCase()) || 0} ${T('savaş', 'wars')}`);
        const shown = [];
        for (const line of lines) { if (shown.join('\n').length + line.length > 3500) break; shown.push(line); }
        if (shown.length < lines.length) shown.push(T(`… ve ${lines.length - shown.length} üye daha`, `… and ${lines.length - shown.length} more`));
        const embed = new EmbedBuilder()
            .setTitle(`💤 ${T(`${days}+ gündür girmeyenler`, `Inactive for ${days}+ days`)}: ${inactive.length}/${members.length}`)
            .setDescription((shown.join('\n') || T('Herkes aktif.', 'Everyone is active.')) + `\n\n${T('Üye listesi okundu', 'Member list read')}: <t:${readAt}:R> ${T('(yenilemek için `/gmembers`)', '(refresh with `/gmembers`)')}`)
            .setColor(0x95A5A6)
            .setFooter({ text: T('Savaş sayısı: son 30 gün', 'War count: last 30 days') });
        if (unknown.length) {
            embed.addFields({ name: T(`Son girişi okunamayan: ${unknown.length}`, `Unreadable last activity: ${unknown.length}`),
                value: unknown.slice(0, 15).map(member => `${member.name} (${member.last_active || '?'})`).join(', ').slice(0, 1000) });
        }
        return interaction.editReply({ embeds: [embed] });
    }
};

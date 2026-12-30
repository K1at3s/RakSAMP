const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { playerTotals, ratio } = require('../utils/warHistory');

// /leaderboard [gun] [siralama] — bolge savaslarinda en iyi 15 grup uyesi.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('leaderboard')
        .setNameLocalizations({ tr: 'siralama', 'en-US': 'leaderboard' })
        .setDescription('Ranks the group members by their zone war results')
        .setDescriptionLocalizations({ tr: 'Grup üyelerini bölge savaşı sonuçlarına göre sıralar', 'en-US': 'Ranks the group members by their zone war results' })
        .addIntegerOption(o => o.setName('days').setNameLocalizations({ tr: 'gun', 'en-US': 'days' }).setMinValue(1).setMaxValue(365)
            .setDescription('Period in days (default: 30)').setDescriptionLocalizations({ tr: 'Kaç günlük dönem (varsayılan: 30)', 'en-US': 'Period in days (default: 30)' }))
        .addStringOption(o => o.setName('sort').setNameLocalizations({ tr: 'olcut', 'en-US': 'sort' })
            .setDescription('What to rank by (default: kills)').setDescriptionLocalizations({ tr: 'Neye göre sıralansın (varsayılan: öldürme)', 'en-US': 'What to rank by (default: kills)' })
            .addChoices(
                { name: 'Kills', name_localizations: { tr: 'Öldürme' }, value: 'kills' },
                { name: 'K/D (at least 3 wars)', name_localizations: { tr: 'K/D (en az 3 savaş)' }, value: 'kd' },
                { name: 'Damage', name_localizations: { tr: 'Hasar' }, value: 'damage' },
                { name: 'Wars joined', name_localizations: { tr: 'Katıldığı savaş' }, value: 'wars' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        const days = interaction.options.getInteger('days') || 30;
        const sort = interaction.options.getString('sort') || 'kills';
        await interaction.deferReply();
        const rows = await playerTotals(db, interaction.guildId, days, { sort });
        if (!rows.length) return interaction.editReply({ content: T(`ℹ️ Son ${days} günde bu ölçüte uyan savaş kaydı yok.`, `ℹ️ No matching war record in the last ${days} days.`) });
        const line = (rank, name, wars, k, a, d, kd, damage) =>
            `${String(rank).padStart(2)} ${String(name).slice(0, 16).padEnd(16)} ${String(wars).padStart(4)} ${String(k).padStart(5)} ${String(a).padStart(4)} ${String(d).padStart(5)} ${String(kd).padStart(5)} ${String(damage).padStart(8)}`;
        const table = [line('#', T('Isim', 'Name'), T('Svs', 'Wars'), 'K', 'A', 'D', 'K/D', 'DMG'),
            ...rows.map((row, i) => line(i + 1, row.player.replace(/`/g, "'"), row.wars, row.kills, row.assists, row.deaths, ratio(row.kills, row.deaths), row.damage))];
        return interaction.editReply({ embeds: [new EmbedBuilder()
            .setTitle(`🏅 ${T('Savaş Sıralaması', 'War Leaderboard')}${guild?.groupName ? ` — ${guild.groupName}` : ''}`)
            .setDescription('```\n' + table.join('\n') + '\n```')
            .setColor(0xF1C40F)
            .setFooter({ text: T(`Son ${days} gün`, `Last ${days} days`) })
            .setTimestamp()] });
    }
};

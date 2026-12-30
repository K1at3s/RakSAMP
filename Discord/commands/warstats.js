const { interactionTranslator, language } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { warSummary, playerTotals, ratio } = require('../utils/warHistory');

// /warstats [gun] [oyuncu] — kaydedilen bolge savaslari (war_results / war_player_stats).
module.exports = {
    data: new SlashCommandBuilder()
        .setName('warstats')
        .setNameLocalizations({ tr: 'savasgecmisi', 'en-US': 'warstats' })
        .setDescription('Shows the recorded zone wars of this group or one player')
        .setDescriptionLocalizations({ tr: 'Grubun veya bir oyuncunun kayıtlı bölge savaşlarını gösterir', 'en-US': 'Shows the recorded zone wars of this group or one player' })
        .addIntegerOption(o => o.setName('days').setNameLocalizations({ tr: 'gun', 'en-US': 'days' }).setMinValue(1).setMaxValue(365)
            .setDescription('Period in days (default: 30)').setDescriptionLocalizations({ tr: 'Kaç günlük dönem (varsayılan: 30)', 'en-US': 'Period in days (default: 30)' }))
        .addStringOption(o => o.setName('player').setNameLocalizations({ tr: 'oyuncu', 'en-US': 'player' }).setMaxLength(24)
            .setDescription('Exact player name (blank = whole group)').setDescriptionLocalizations({ tr: 'Tam oyuncu adı (boş = tüm grup)', 'en-US': 'Exact player name (blank = whole group)' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        const days = interaction.options.getInteger('days') || 30;
        const player = (interaction.options.getString('player') || '').trim();
        await interaction.deferReply();
        const embed = new EmbedBuilder().setColor(0xE67E22).setTimestamp().setFooter({ text: T(`Son ${days} gün`, `Last ${days} days`) });

        if (player) {
            const [row] = await playerTotals(db, interaction.guildId, days, { player, limit: 1 });
            if (!row) return interaction.editReply({ content: T(`❌ Son ${days} günde **${player}** için savaş kaydı yok.`, `❌ No war record for **${player}** in the last ${days} days.`) });
            embed.setTitle(`⚔️ ${row.player}`).addFields(
                { name: T('Savaş', 'Wars'), value: `${row.wars} (${row.wins} ${T('galibiyet', 'won')})`, inline: true },
                { name: 'K / A / D', value: `${row.kills} / ${row.assists} / ${row.deaths}`, inline: true },
                { name: 'K/D', value: ratio(row.kills, row.deaths), inline: true },
                { name: T('Hasar', 'Damage'), value: `${row.damage} (${T('savaş başına', 'per war')} ${Math.round(row.damage / row.wars)})`, inline: true },
                { name: T('En iyi savaş', 'Best war'), value: `${row.best} ${T('öldürme', 'kills')}`, inline: true });
            return interaction.editReply({ embeds: [embed] });
        }

        const total = await warSummary(db, interaction.guildId, days);
        if (!total.wars) return interaction.editReply({ content: T(`ℹ️ Son ${days} günde kayıtlı savaş yok. Savaşlar bot oyundayken kaydedilir.`, `ℹ️ No recorded war in the last ${days} days. Wars are recorded while the bot is in game.`) });
        const locale = language(guild, interaction) === 'tr' ? 'tr-TR' : 'en-GB';
        const lines = total.recent.map(war => {
            const when = new Date(war.started_at).toLocaleString(locale, { timeZone: 'Europe/Istanbul', day: '2-digit', month: '2-digit', hour: '2-digit', minute: '2-digit' });
            return `${war.won ? '🏆' : '💀'} \`${when}\` **${war.enemy_group || '?'}** ${war.zone ? `#${war.zone} ` : ''}— ${war.own_kills}:${war.enemy_kills}${war.mvp && war.mvp !== '?' ? ` · ⭐ ${war.mvp}` : ''}`;
        });
        embed.setTitle(`⚔️ ${T('Savaş Geçmişi', 'War History')}${guild?.groupName ? ` — ${guild.groupName}` : ''}`)
            .setDescription(`**${T('Son savaşlar', 'Recent wars')}**\n${lines.join('\n')}`.slice(0, 4000))
            .addFields(
                { name: T('Savaş', 'Wars'), value: String(total.wars), inline: true },
                { name: T('Galibiyet', 'Won'), value: `${total.wins} (%${Math.round(total.wins * 100 / total.wars)})`, inline: true },
                { name: T('Öldürme : Ölüm', 'Kills : Deaths'), value: `${total.kills} : ${total.deaths} (${ratio(total.kills, total.deaths)})`, inline: true });
        return interaction.editReply({ embeds: [embed] });
    }
};

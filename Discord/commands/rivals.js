const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { readRivals, percent } = require('../utils/rivals');
const { ratio } = require('../utils/warHistory');

const hourRange = hour => `${String(hour).padStart(2, '0')}:00–${String((hour + 1) % 24).padStart(2, '0')}:00`;

// /rivals [gun] [grup] — rakip gruplara gore kazanma orani ve savaslarin yogun oldugu saatler.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('rivals')
        .setNameLocalizations({ tr: 'rakipler', 'en-US': 'rivals' })
        .setDescription('Shows the results against each enemy group and the busiest war hours')
        .setDescriptionLocalizations({ tr: 'Rakip gruplara karşı sonuçları ve savaşların yoğun saatlerini gösterir', 'en-US': 'Shows the results against each enemy group and the busiest war hours' })
        .addIntegerOption(o => o.setName('days').setNameLocalizations({ tr: 'gun', 'en-US': 'days' }).setMinValue(1).setMaxValue(365)
            .setDescription('Period in days (default: 30)').setDescriptionLocalizations({ tr: 'Kaç günlük dönem (varsayılan: 30)', 'en-US': 'Period in days (default: 30)' }))
        .addStringOption(o => o.setName('group').setNameLocalizations({ tr: 'grup', 'en-US': 'group' }).setMaxLength(96)
            .setDescription('Part of one enemy group name (blank = all)').setDescriptionLocalizations({ tr: 'Tek bir rakibin adının bir kısmı (boş = hepsi)', 'en-US': 'Part of one enemy group name (blank = all)' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        const days = interaction.options.getInteger('days') || 30;
        const enemy = (interaction.options.getString('group') || '').trim();
        await interaction.deferReply();
        const found = await readRivals(db, interaction.guildId, days, enemy);
        if (!found.total) {
            return interaction.editReply({ content: enemy
                ? T(`ℹ️ Son ${days} günde **${enemy}** ile kayıtlı savaş yok.`, `ℹ️ No recorded war against **${enemy}** in the last ${days} days.`)
                : T(`ℹ️ Son ${days} günde kayıtlı savaş yok.`, `ℹ️ No recorded war in the last ${days} days.`) });
        }
        const wars = T('savaş', 'wars'), won = T('kazanıldı', 'won');
        const lines = found.rivals.slice(0, 15).map(rival =>
            `${percent(rival) >= 50 ? '🟢' : '🔴'} **${rival.name}** — ${rival.wins}/${rival.wars} ${won} (%${percent(rival)}) · K/D ${ratio(rival.kills, rival.deaths)} · <t:${Math.floor(rival.last / 1000)}:R>`);
        if (found.rivals.length > 15) lines.push(T(`… ve ${found.rivals.length - 15} grup daha`, `… and ${found.rivals.length - 15} more groups`));
        const weekdays = T('Pzt Sal Çar Per Cum Cmt Paz', 'Mon Tue Wed Thu Fri Sat Sun').split(' ');
        const top = (entries, count, name) => entries.slice(0, count).map(entry => `${name(entry.key)} — ${entry.wars} ${wars}, %${percent(entry)} ${won}`).join('\n') || '—';
        return interaction.editReply({ embeds: [new EmbedBuilder().setColor(0xC0392B).setTimestamp()
            .setTitle(`🎯 ${T('Rakip Analizi', 'Rivals')}${guild?.groupName ? ` — ${guild.groupName}` : ''}`)
            .setDescription(lines.join('\n').slice(0, 4000))
            .addFields(
                { name: T('Yoğun saatler', 'Busiest hours'), value: top(found.hours, 4, hourRange), inline: true },
                { name: T('Yoğun günler', 'Busiest days'), value: top(found.days, 3, day => weekdays[day]), inline: true },
                { name: T('En çok savaşılan bölgeler', 'Most contested zones'), value: top(found.zones, 4, zone => `#${zone}`), inline: true })
            .setFooter({ text: T(`Son ${days} gün · ${found.total.wars} savaş, %${percent(found.total)} kazanıldı · Türkiye saati`, `Last ${days} days · ${found.total.wars} wars, ${percent(found.total)}% won · Turkish time`) })] });
    }
};

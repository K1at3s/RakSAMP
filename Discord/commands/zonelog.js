const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, EmbedBuilder } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { zoneChanges, groupKey } = require('../utils/zoneHistory');

// /zonelog [gun] [bolge] [grup] — hangi bolge kimden kime gecti (zone_changes).
module.exports = {
    data: new SlashCommandBuilder()
        .setName('zonelog')
        .setNameLocalizations({ tr: 'bolgegecmisi', 'en-US': 'zonelog' })
        .setDescription('Shows which zones changed hands')
        .setDescriptionLocalizations({ tr: 'Hangi bölgelerin el değiştirdiğini gösterir', 'en-US': 'Shows which zones changed hands' })
        .addIntegerOption(o => o.setName('days').setNameLocalizations({ tr: 'gun', 'en-US': 'days' }).setMinValue(1).setMaxValue(365)
            .setDescription('Period in days (default: 7)').setDescriptionLocalizations({ tr: 'Kaç günlük dönem (varsayılan: 7)', 'en-US': 'Period in days (default: 7)' }))
        .addIntegerOption(o => o.setName('zone').setNameLocalizations({ tr: 'bolge', 'en-US': 'zone' }).setMinValue(0).setMaxValue(2047)
            .setDescription('Only this zone number').setDescriptionLocalizations({ tr: 'Yalnızca bu bölge numarası', 'en-US': 'Only this zone number' }))
        .addStringOption(o => o.setName('group').setNameLocalizations({ tr: 'grup', 'en-US': 'group' }).setMaxLength(96)
            .setDescription('Part of a group name (blank = own group, * = everyone)').setDescriptionLocalizations({ tr: 'Grup adının bir kısmı (boş = kendi grubun, * = herkes)', 'en-US': 'Part of a group name (blank = own group, * = everyone)' })),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const guild = await Guild.findOne({ guildId: interaction.guildId });
        const days = interaction.options.getInteger('days') || 7;
        const zone = interaction.options.getInteger('zone');
        const asked = (interaction.options.getString('group') || '').trim();
        const group = asked === '*' ? '' : asked || (zone === null ? guild?.groupName || '' : '');
        await interaction.deferReply({ ephemeral: true });
        const found = await zoneChanges(db, { days, zone, group });
        const lines = [];
        if (zone !== null) {
            const [owner] = await db.execute('SELECT group_name, seen_at FROM zone_owners WHERE zone=?', [zone]);
            lines.push(owner ? T(`Son bilinen sahibi: **${owner.group_name}**`, `Last known owner: **${owner.group_name}**`) + ` (<t:${Math.floor(new Date(owner.seen_at) / 1000)}:R>)`
                : T('Bu bölgenin sahibi henüz görülmedi.', 'The owner of this zone has not been seen yet.'), '');
        }
        const mine = groupKey(group || guild?.groupName);
        const is = name => mine && groupKey(name).includes(mine);
        lines.push(...found.rows.map(row => `${is(row.new_group) ? '🟢' : is(row.old_group) ? '🔴' : '⚪'} <t:${Math.floor(new Date(row.changed_at) / 1000)}:f> **#${row.zone}** ${row.old_group} → **${row.new_group}**${row.source === 'war' ? ' ⚔️' : ''}`));
        if (!found.rows.length) lines.push(T(`Son ${days} günde kayıtlı değişiklik yok.`, `No recorded change in the last ${days} days.`));
        else if (found.changes > found.rows.length) lines.push(T(`… ve ${found.changes - found.rows.length} eski kayıt daha`, `… and ${found.changes - found.rows.length} older ones`));
        const embed = new EmbedBuilder().setColor(0x9B59B6)
            .setTitle(`🗺️ ${T('Bölge Geçmişi', 'Zone History')}${zone === null ? '' : ` — #${zone}`}${group ? ` — ${group}` : ''}`.slice(0, 256))
            .setDescription(lines.join('\n').slice(0, 4000))
            .setFooter({ text: T(`Son ${days} gün · ⚔️ savaş sonucu; diğerleri botun fark ettiği an`, `Last ${days} days · ⚔️ war result; the others when the bot noticed`) });
        if (group && found.changes) embed.addFields({ name: T('Kazanılan', 'Gained'), value: String(found.won), inline: true }, { name: T('Kaybedilen', 'Lost'), value: String(found.lost), inline: true });
        return interaction.editReply({ embeds: [embed] });
    }
};

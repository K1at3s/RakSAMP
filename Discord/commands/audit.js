const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits, EmbedBuilder } = require('discord.js');
const db = require('../db');
const { KEEP_DAYS } = require('../utils/commandAudit');

// /audit [kisi] — bota verilen Discord komutlarinin kalici kaydi (command_audit).
module.exports = {
    data: new SlashCommandBuilder()
        .setName('audit')
        .setNameLocalizations({ tr: 'denetim', 'en-US': 'audit' })
        .setDescription('Shows who used which bot command and its result')
        .setDescriptionLocalizations({ tr: 'Kimin hangi bot komutunu kullandığını ve sonucunu gösterir', 'en-US': 'Shows who used which bot command and its result' })
        .addUserOption(o => o.setName('user').setNameLocalizations({ tr: 'kisi', 'en-US': 'user' })
            .setDescription('Only the commands of this person').setDescriptionLocalizations({ tr: 'Yalnızca bu kişinin komutları', 'en-US': 'Only the commands of this person' }))
        .setDefaultMemberPermissions(PermissionFlagsBits.ManageGuild),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        if (!interaction.memberPermissions?.has(PermissionFlagsBits.ManageGuild)) {
            return interaction.reply({ content: T('❌ Bu komut için Sunucuyu Yönet yetkisi gerekir.', '❌ This command needs the Manage Server permission.'), ephemeral: true });
        }
        await interaction.deferReply({ ephemeral: true });
        const user = interaction.options.getUser('user');
        const rows = await db.execute(
            `SELECT user_id, command, detail, status, created_at FROM command_audit WHERE guild_id=?${user ? ' AND user_id=?' : ''} ORDER BY created_at DESC, id DESC LIMIT 25`,
            user ? [interaction.guildId, user.id] : [interaction.guildId]);
        if (!rows.length) return interaction.editReply({ content: T('ℹ️ Kayıt yok.', 'ℹ️ No records.') });
        const icons = { sent: '▫️', error: '❌', succeeded: '✅', failed: '❌', timeout: '⌛' };
        const lines = rows.map(row => {
            const [status, reason] = row.status.split(':');
            const detail = (row.detail || '').replace(/`/g, "'").slice(0, 80);
            return `${icons[status] || '▫️'} <t:${Math.floor(new Date(row.created_at) / 1000)}:f> <@${row.user_id}> \`/${row.command}${detail ? ` ${detail}` : ''}\`${reason ? ` (${reason})` : ''}`;
        });
        return interaction.editReply({ embeds: [new EmbedBuilder()
            .setTitle(T('🧾 Komut Kaydı', '🧾 Command Log'))
            .setDescription(lines.join('\n').slice(0, 4000))
            .setColor(0x7F8C8D)
            .setFooter({ text: T(`Kayıtlar ${KEEP_DAYS} gün saklanır; mesaj metinleri yazılmaz.`, `Records are kept for ${KEEP_DAYS} days; message texts are not stored.`) })] });
    }
};

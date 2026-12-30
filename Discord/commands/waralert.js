const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits } = require('discord.js');
const Guild = require('../models').Guild;

// /waralert [durum] [rol] — savas baslayinca bolge savasi kanalina mesaj; rol verilirse etiketlenir.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('waralert')
        .setNameLocalizations({ tr: 'savasuyari', 'en-US': 'waralert' })
        .setDescription('Shows or sets the message sent when a zone war starts')
        .setDescriptionLocalizations({ tr: 'Bölge savaşı başlayınca atılan mesajı gösterir veya ayarlar', 'en-US': 'Shows or sets the message sent when a zone war starts' })
        .addStringOption(o => o.setName('state').setNameLocalizations({ tr: 'durum', 'en-US': 'state' })
            .setDescription('Turn the alert on or off (blank = show)').setDescriptionLocalizations({ tr: 'Uyarıyı aç veya kapat (boş = göster)', 'en-US': 'Turn the alert on or off (blank = show)' })
            .addChoices(
                { name: 'on', name_localizations: { tr: 'aç' }, value: 'on' },
                { name: 'off', name_localizations: { tr: 'kapat' }, value: 'off' }))
        .addRoleOption(o => o.setName('role').setNameLocalizations({ tr: 'rol', 'en-US': 'role' })
            .setDescription('Role to mention (blank = no mention)').setDescriptionLocalizations({ tr: 'Etiketlenecek rol (boş = etiketsiz)', 'en-US': 'Role to mention (blank = no mention)' }))
        .setDefaultMemberPermissions(PermissionFlagsBits.ManageGuild),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        if (!interaction.memberPermissions?.has(PermissionFlagsBits.ManageGuild)) {
            return interaction.reply({ content: T('❌ Bu komut için Sunucuyu Yönet yetkisi gerekir.', '❌ This command needs the Manage Server permission.'), ephemeral: true });
        }
        const state = interaction.options.getString('state');
        const role = interaction.options.getRole('role');
        let guild = await Guild.findOne({ guildId: interaction.guildId });
        if (state || role) {
            guild = await Guild.findOneAndUpdate({ guildId: interaction.guildId },
                { $set: { warAlertEnabled: state !== 'off', warAlertRoleId: state === 'off' ? null : role?.id || null } }, { upsert: true });
        }
        const lines = [guild?.warAlertEnabled === false
            ? T('🔕 Savaş başlangıç uyarısı **kapalı**.', '🔕 The war start alert is **off**.')
            : T('🔔 Savaş başlangıç uyarısı **açık**', '🔔 The war start alert is **on**') + (guild?.warAlertRoleId
                ? T(', etiket: ', ', mention: ') + (guild.warAlertRoleId === interaction.guildId ? '@everyone' : `<@&${guild.warAlertRoleId}>`) + '.'
                : T(' (etiketsiz).', ' (no mention).'))];
        if (guild?.warAlertEnabled !== false && !guild?.zoneWarChannelId) {
            lines.push(T('⚠️ Bölge savaşı kanalı ayarlı değil: `/kanalayarla zone-war <kanal>`', '⚠️ No zone war channel is set: `/setchannel zone-war <channel>`'));
        }
        return interaction.reply({ content: lines.join('\n'), ephemeral: true, allowedMentions: { parse: [] } });
    }
};

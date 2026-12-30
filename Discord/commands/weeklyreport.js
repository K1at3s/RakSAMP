const { interactionTranslator, language } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { collect, render, WEEK } = require('../utils/weeklyReport');

// /weeklyreport [durum] — pazartesi raporunu ac/kapat; bos birakilirsa son 7 gunun onizlemesi.
module.exports = {
    data: new SlashCommandBuilder()
        .setName('weeklyreport')
        .setNameLocalizations({ tr: 'haftalikrapor', 'en-US': 'weeklyreport' })
        .setDescription('Previews the last 7 days, or turns the Monday report on or off')
        .setDescriptionLocalizations({ tr: 'Son 7 günün önizlemesi; pazartesi raporunu açar veya kapatır', 'en-US': 'Previews the last 7 days, or turns the Monday report on or off' })
        .addStringOption(o => o.setName('state').setNameLocalizations({ tr: 'durum', 'en-US': 'state' })
            .setDescription('Turn the report on or off (blank = preview)').setDescriptionLocalizations({ tr: 'Raporu aç veya kapat (boş = önizleme)', 'en-US': 'Turn the report on or off (blank = preview)' })
            .addChoices(
                { name: 'on', name_localizations: { tr: 'aç' }, value: 'on' },
                { name: 'off', name_localizations: { tr: 'kapat' }, value: 'off' }))
        .setDefaultMemberPermissions(PermissionFlagsBits.ManageGuild),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        if (!interaction.memberPermissions?.has(PermissionFlagsBits.ManageGuild)) {
            return interaction.reply({ content: T('❌ Bu komut için Sunucuyu Yönet yetkisi gerekir.', '❌ This command needs the Manage Server permission.'), ephemeral: true });
        }
        await interaction.deferReply({ ephemeral: true });
        const state = interaction.options.getString('state');
        const guild = state
            ? await Guild.findOneAndUpdate({ guildId: interaction.guildId }, { $set: { weeklyReportEnabled: state === 'on' } }, { upsert: true })
            : await Guild.findOne({ guildId: interaction.guildId });
        const channel = guild?.zoneWarChannelId || guild?.botCommandsChannelId;
        const status = guild?.weeklyReportEnabled === false
            ? T('🔕 Haftalık rapor **kapalı**.', '🔕 The weekly report is **off**.')
            : channel
                ? T(`🔔 Haftalık rapor **açık**: pazartesi 10:00'da <#${channel}> kanalına.`, `🔔 The weekly report is **on**: Mondays at 10:00 (Turkish time) in <#${channel}>.`)
                : T('⚠️ Rapor için kanal yok: `/kanalayarla zone-war <kanal>`', '⚠️ No channel for the report: `/setchannel zone-war <channel>`');
        if (state) return interaction.editReply({ content: status });
        const now = Date.now();
        const report = await collect(db, guild || { guildId: interaction.guildId }, now - WEEK, now, now);
        return interaction.editReply({ content: status, embeds: [render(report, guild || {}, language(guild, interaction) === 'tr')] });
    }
};

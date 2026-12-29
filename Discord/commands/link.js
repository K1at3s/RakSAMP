const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits } = require('discord.js');
const db = require('../db');
const Guild = require('../models').Guild;
const { HWID_PATTERN } = require('../utils/clientAuth');

module.exports = {
    data: new SlashCommandBuilder()
        .setName('link')
        .setNameLocalizations({ tr: 'bagla', 'en-US': 'link' })
        .setDescription("Links this server to your RakSAMP HWID")
        .setDescriptionLocalizations({ tr: "Bu sunucuyu RakSAMP HWID'nize bağlar", 'en-US': "Links this server to your RakSAMP HWID" })
        .addStringOption(o => o.setName('hwid')
            .setDescription("HWID shown by RakSAMP").setDescriptionLocalizations({"tr": "RakSAMP’in gösterdiği HWID kodu", "en-US": "HWID shown by RakSAMP"})
            .setRequired(true))
        .setDefaultMemberPermissions(PermissionFlagsBits.Administrator),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        const hwid = interaction.options.getString('hwid').trim().toUpperCase();
        if (!HWID_PATTERN.test(hwid)) {
            return interaction.reply({ content: T("❌ Geçersiz HWID. İstemcinin panoya kopyaladığı `BURHAN2-…` kodunu yapıştır.", "❌ Invalid HWID. Paste the `BURHAN2-…` code the client copied to the clipboard."), ephemeral: true });
        }
        // Knowing an HWID must not be enough to take over a bot that belongs to another server.
        const others = await db.execute('SELECT guild_id FROM guilds WHERE JSON_CONTAINS(linked_hwids, JSON_QUOTE(?)) AND guild_id<>? LIMIT 1', [hwid, interaction.guildId]);
        if (others.length) {
            return interaction.reply({ content: T("❌ Bu istemci başka bir sunucuya bağlı. Önce oradan `/unlink` ya da oyunda `?unlink` kullan.", "❌ This client is linked to another server. Use `/unlink` there or `?unlink` in game first."), ephemeral: true });
        }

        const guild = await Guild.findOneAndUpdate(
            { guildId: interaction.guildId },
            { $addToSet: { linkedHwids: hwid } },
            { upsert: true, new: true, setDefaultsOnInsert: true }
        );

        await interaction.reply({
            content: T(`✅ Bu sunucu **\`${hwid}\`** RakSAMP istemcisine bağlandı.\n`, `✅ This server is now linked to RakSAMP client **\`${hwid}\`**.\n`) +
                T("Bağlı HWID’ler: ", "Linked HWIDs: ") + guild.linkedHwids.map(h => `\`${h}\``).join(', '),
            ephemeral: true
        });
    }
};

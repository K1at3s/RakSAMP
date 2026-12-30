const { interactionTranslator } = require('../utils/i18n');
const { SlashCommandBuilder, PermissionFlagsBits } = require('discord.js');
const { getPanel, LOGIN_MS } = require('../utils/panel');

// /panel — web paneline tek kullanimlik giris baglantisi (yalnizca yonetici, yalnizca kendisi gorur).
module.exports = {
    data: new SlashCommandBuilder()
        .setName('panel')
        .setNameLocalizations({ tr: 'panel', 'en-US': 'panel' })
        .setDescription('Gives you a one-time link to the web panel')
        .setDescriptionLocalizations({ tr: 'Web paneli için tek kullanımlık bağlantı verir', 'en-US': 'Gives you a one-time link to the web panel' })
        .setDefaultMemberPermissions(PermissionFlagsBits.ManageGuild),
    async execute(interaction) {
        const T = await interactionTranslator(interaction);
        if (!interaction.memberPermissions?.has(PermissionFlagsBits.ManageGuild)) {
            return interaction.reply({ content: T('❌ Bu komut için Sunucuyu Yönet yetkisi gerekir.', '❌ This command needs the Manage Server permission.'), ephemeral: true });
        }
        const panel = getPanel();
        if (!panel) return interaction.reply({ content: T('ℹ️ Web paneli kapalı. Açmak için backend `.env` dosyasında `PANEL_URL` ayarlanmalı.', 'ℹ️ The web panel is off. Set `PANEL_URL` in the `.env` of the backend to turn it on.'), ephemeral: true });
        const link = panel.createLoginLink(interaction.guildId, interaction.user), minutes = LOGIN_MS / 60000;
        return interaction.reply({ content: T(`🔑 [Paneli aç](<${link}>)\nBağlantı ${minutes} dakika geçerlidir ve bir kez kullanılır. Kimseyle paylaşma.`, `🔑 [Open the panel](<${link}>)\nThe link works once and for ${minutes} minutes. Do not share it.`), ephemeral: true });
    }
};

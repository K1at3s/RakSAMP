const { interactionTranslator, translator } = require('../utils/i18n');
﻿const fs = require('fs');
const path = require('path');
const { Collection } = require('discord.js');
const { auditCommand } = require('../utils/commandAudit');

const commands = new Collection();
const commandsDir = path.join(__dirname, '..', 'commands');

// commands/ klasorundeki tum komutlari yukle
function loadCommands() {
    commands.clear();
    const files = fs.readdirSync(commandsDir).filter(f => f.endsWith('.js'));
    for (const file of files) {
        const cmd = require(path.join(commandsDir, file));
        if (cmd && cmd.data) {
            commands.set(cmd.data.name, cmd);
        }
    }
    console.log(`✅ ${commands.size} komut yuklendi.`);
    return commands;
}

// Slash komutlari botun bulundugu her sunucuya kaydet (aninda gorunur)
async function registerCommands(client) {
    const data = commands.map(c => c.data.toJSON());
    for (const guild of client.guilds.cache.values()) {
        await guild.commands.set(data);
    }
    console.log(`🆕 ${data.length} slash komut ${client.guilds.cache.size} sunucuya kaydedildi.`);
}

async function registerForGuild(guild, data) {
    await guild.commands.set(data);
}

async function handleInteraction(interaction) {
    if (!interaction.isChatInputCommand()) return;

    const cmd = commands.get(interaction.commandName);
    if (!cmd) return;

    try {
        await cmd.execute(interaction);
        auditCommand(interaction, 'sent');
    } catch (e) {
        auditCommand(interaction, 'error');
        console.error(`Komut hatasi (${interaction.commandName}):`, e);
        const T = await interactionTranslator(interaction).catch(() => translator(null, interaction));
        const msg = { content: T('❌ Komut çalıştırılırken hata oluştu.', '❌ An error occurred while running this command.'), ephemeral: true };
        if (interaction.replied || interaction.deferred) {
            await interaction.followUp(msg).catch(() => {});
        } else {
            await interaction.reply(msg).catch(() => {});
        }
    }
}

module.exports = { loadCommands, registerCommands, registerForGuild, handleInteraction, commands };

const { isOnline } = require('./clientPresence');

// Ortak yetki + baglanti yardimcilari (komutlar arasi tekrari onlemek icin).
// grole/grank/gkick/ginv/pm gibi yazma komutlari bu kapidan gecer.

// guild.allowedRoleId ayarliysa o rol gerekir; Administrator/ManageGuild/sunucu sahibi her zaman gecer.
// Rol ayarlanmamissa yalnizca yoneticiler kullanir. Herkese acmak icin @everyone rolu secilir.
function hasGroupPermission(interaction, guild) {
    const member = interaction.member;
    if (!member) return false;
    const roleId = guild?.allowedRoleId;
    if (roleId && (roleId === interaction.guildId || member.roles?.cache?.has(roleId) ||
        (Array.isArray(member.roles) && member.roles.includes(roleId)))) return true;
    if (member.permissions && (member.permissions.has('Administrator') || member.permissions.has('ManageGuild'))) return true;
    if (interaction.guild && interaction.guild.ownerId === interaction.user.id) return true;
    return false;
}

// Komutlari alacak bot: /bots ile secilen, yoksa oyundaki ilk bot, o da yoksa ilk bagli HWID.
function getLinkedHwid(guild) {
    const linked = Array.isArray(guild?.linkedHwids) ? guild.linkedHwids : [];
    if (linked.includes(guild?.activeHwid)) return guild.activeHwid;
    return linked.find(isOnline) || linked[0] || null;
}

module.exports = { hasGroupPermission, getLinkedHwid };

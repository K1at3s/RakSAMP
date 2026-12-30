// Kalici komut kaydi (command_audit): kim, ne zaman, hangi komutu verdi, sonuc ne oldu.
// Mesaj metinleri ve HWID'ler saklanmaz; /send icin yalnizca komutun ilk kelimesi yazilir.
const crypto = require('crypto');
const db = require('../db');
const { maskHwid } = require('./clientAuth');

const KEEP_DAYS = 90;
const PRIVATE_TEXT = { pm: ['mesaj'], announce: ['mesaj'], backup: ['mesaj'] };

function describeOptions(command, options = []) {
    return options.map(option => {
        if (option.options) return [option.name, describeOptions(command, option.options)].filter(Boolean).join(' ');
        let value = String(option.value);
        if (PRIVATE_TEXT[command]?.includes(option.name)) value = '…';
        else if (command === 'send') value = value.trim().split(/\s+/)[0] + (/\s/.test(value.trim()) ? ' …' : '');
        else if (/^BURHAN/i.test(value)) value = maskHwid(value);
        return `${option.name}:${value.slice(0, 80)}`;
    }).join(' ').slice(0, 255);
}

function save(row) {
    return db.execute(
        `INSERT INTO command_audit (id, guild_id, user_id, user_name, command, detail, status) VALUES (?,?,?,?,?,?,?)
         ON DUPLICATE KEY UPDATE status=IF(VALUES(status)='sent', status, VALUES(status))`,
        [row.id, row.guildId, row.userId, row.userName, row.command, row.detail, row.status]
    ).catch(err => console.error('Komut kaydi yazilamadi:', err.message));
}

function base(interaction) {
    return {
        id: String(interaction.id), guildId: String(interaction.guildId || ''),
        userId: String(interaction.user?.id || ''), userName: String(interaction.user?.username || '').slice(0, 64)
    };
}

// Slash komutu calisti ('sent') veya hata verdi ('error').
function auditCommand(interaction, status) {
    return save({ ...base(interaction), command: interaction.commandName, detail: describeOptions(interaction.commandName, interaction.options?.data), status });
}

// Oyundan dogrulanan komutlarin (grole/grank/gkick/ginvite) kesin sonucu.
function auditResult(interaction, command, status, reason) {
    const change = command.role || command.rank || '';
    return save({
        ...base(interaction), command: command.type,
        detail: `${command.target || ''}${change ? ` → ${change}` : ''}`.slice(0, 255), status: reason ? `${status}:${reason}`.slice(0, 48) : status
    });
}

// Girisler ve ayar degisiklikleri web panelinden.
function auditPanel(session, detail) {
    return save({
        id: `p${crypto.randomBytes(15).toString('hex')}`, guildId: session.guildId, userId: session.userId, userName: session.userName,
        command: 'panel', detail: detail.slice(0, 255), status: 'succeeded'
    });
}

const pruneAudit = () => db.execute('DELETE FROM command_audit WHERE created_at < ?', [new Date(Date.now() - KEEP_DAYS * 86400000)]);

module.exports = { auditCommand, auditResult, auditPanel, describeOptions, pruneAudit, KEEP_DAYS };

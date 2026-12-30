// /gmembers ile toplanan uye listesi (group_members) ve "son aktif" metninin gune cevrilmesi.
const DAY = 86400000;
const UNITS = {
    second: 1 / 86400, sec: 1 / 86400, saniye: 1 / 86400, sn: 1 / 86400,
    minute: 1 / 1440, min: 1 / 1440, m: 1 / 1440, dakika: 1 / 1440, dk: 1 / 1440,
    hour: 1 / 24, hr: 1 / 24, h: 1 / 24, saat: 1 / 24,
    day: 1, d: 1, 'gün': 1, gun: 1, week: 7, w: 7, hafta: 7, month: 30, mo: 30, ay: 30, year: 365, y: 365, 'yıl': 365, yil: 365
};

// "Online" -> 0, "2 days ago" -> 2, "1 day, 6 hours" -> 1.25; taninmayan metin -> null.
function parseLastActive(text, now = Date.now()) {
    const value = String(text || '').trim().toLowerCase();
    if (/^(online|now|just now|today|çevrimiçi|şimdi|bugün)$/.test(value)) return 0;
    if (/^(yesterday|dün)$/.test(value)) return 1;
    const date = /^(\d{4})-(\d{2})-(\d{2})\b/.exec(value);
    if (date) return Math.max(0, (now - Date.UTC(+date[1], +date[2] - 1, +date[3])) / DAY);
    let days = null;
    for (const [, count, unit] of value.matchAll(/(\d+)\s*([a-zçğıöşü]+)/g)) {
        const size = UNITS[unit] ?? UNITS[unit.replace(/s$/, '')];
        if (size === undefined) return null;
        days = (days || 0) + count * size;
    }
    return days;
}

async function saveRoster(db, guildId, rows, now = Date.now()) {
    const stamp = new Date(Math.floor(now / 1000) * 1000); // DATETIME saniyeye yuvarlar; asagidaki karsilastirma tam tutmali
    const text = (value, size) => String(value || '').trim().slice(0, size);
    const members = rows.filter(row => text(row?.name, 64)).map(row => {
        const days = parseLastActive(row.lastActive, now);
        return [guildId, text(row.name, 64), text(row.accountId, 16), text(row.rank, 64), text(row.role, 64), text(row.vip, 32),
            text(row.lastActive, 64), days === null ? null : new Date(stamp.getTime() - days * DAY), stamp];
    });
    if (!members.length) return 0;
    await db.query(
        `INSERT INTO group_members (guild_id, name, account_id, rank_name, role, vip, last_active, last_active_at, updated_at) VALUES ?
         ON DUPLICATE KEY UPDATE account_id=IF(VALUES(account_id)='', account_id, VALUES(account_id)), rank_name=VALUES(rank_name), role=VALUES(role),
         vip=VALUES(vip), last_active=VALUES(last_active), last_active_at=VALUES(last_active_at), updated_at=VALUES(updated_at)`, [members]);
    await db.execute('DELETE FROM group_members WHERE guild_id=? AND updated_at<?', [guildId, stamp]); // gruptan ayrilanlar
    return members.length;
}

async function readRoster(db, guildId) {
    return db.execute('SELECT name, rank_name, role, last_active, last_active_at, updated_at FROM group_members WHERE guild_id=? ORDER BY last_active_at IS NULL, last_active_at, name', [guildId]);
}

module.exports = { parseLastActive, saveRoster, readRoster, DAY };

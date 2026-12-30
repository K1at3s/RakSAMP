// Who fights us, how those wars end and when they happen (war_results).
const { since } = require('./warHistory');

const clock = new Intl.DateTimeFormat('en-GB', { timeZone: 'Europe/Istanbul', weekday: 'short', hour: '2-digit', hourCycle: 'h23' });
const DAYS = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];

function tally(target, key, row) {
    const entry = target.get(key) || { key, wars: 0, wins: 0, kills: 0, deaths: 0, last: 0 };
    entry.wars++;
    entry.wins += Number(row.won) ? 1 : 0;
    entry.kills += Number(row.own_kills) || 0;
    entry.deaths += Number(row.enemy_kills) || 0;
    entry.last = Math.max(entry.last, +new Date(row.started_at));
    target.set(key, entry);
}

const most = map => [...map.values()].sort((a, b) => b.wars - a.wars || b.last - a.last);

function summarizeRivals(rows) {
    const groups = new Map(), hours = new Map(), days = new Map(), zones = new Map(), names = new Map(), total = new Map();
    for (const row of rows) {
        const name = String(row.enemy_group || '?').trim() || '?', key = name.toLowerCase();
        if (!names.has(key)) names.set(key, name);
        const parts = Object.fromEntries(clock.formatToParts(new Date(row.started_at)).map(part => [part.type, part.value]));
        tally(groups, key, row);
        tally(hours, Number(parts.hour), row);
        tally(days, DAYS.indexOf(parts.weekday), row);
        if (row.zone) tally(zones, String(row.zone), row);
        tally(total, 'all', row);
    }
    return { total: total.get('all') || null, rivals: most(groups).map(entry => ({ ...entry, name: names.get(entry.key) })), hours: most(hours), days: most(days), zones: most(zones) };
}

async function readRivals(db, guildId, days, enemy = '') {
    const rows = await db.execute(
        'SELECT enemy_group, zone, won, own_kills, enemy_kills, started_at FROM war_results WHERE guild_id=? AND ended_at IS NOT NULL AND started_at>=? ORDER BY started_at DESC LIMIT 20000', [guildId, since(days)]);
    const wanted = enemy.toLowerCase();
    return summarizeRivals(wanted ? rows.filter(row => String(row.enemy_group || '').toLowerCase().includes(wanted)) : rows);
}

const percent = entry => Math.round(entry.wins * 100 / entry.wars);

module.exports = { readRivals, summarizeRivals, percent };

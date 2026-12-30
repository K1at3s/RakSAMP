// Zone owners over time: zone_owners holds the last known owner, zone_changes one row per change.
// Sources: the zone scan of the bots (POST /api/groups, only zones that are flashing at that moment) and
// the result of our own wars. A scan therefore tells when a change was noticed, not when it happened.
const CONFIRM_MS = 3 * 60 * 1000; // a bot that has not learned the new owner yet still reports the old one
const WAR_MS = 10 * 60 * 1000;

// The game, the chat and the scan do not always write a group name the same way.
const groupKey = name => String(name || '').toLowerCase().replace(/[^\p{L}\p{N}]+/gu, '') || String(name || '').trim();
const isOwner = name => !['', 'free'].includes(groupKey(name)); // "Free" also means that the owner is offline

function createZoneHistory(db, now = () => Date.now()) {
    const waiting = new Map(); // zone -> { key, since }: a new owner that is not confirmed yet

    async function setOwner(current, zone, group, source, at) {
        const time = new Date(Math.floor(at / 1000) * 1000);
        waiting.delete(zone);
        if (!current) {
            await db.execute('INSERT IGNORE INTO zone_owners (zone, group_name, since, seen_at) VALUES (?,?,?,?)', [zone, group, time, time]);
            return null;
        }
        const updated = await db.execute('UPDATE zone_owners SET group_name=?, since=?, seen_at=? WHERE zone=? AND group_name=?', [group, time, time, zone, current.group_name]);
        if (updated.affectedRows !== 1) return null; // another request was faster
        await db.execute('INSERT INTO zone_changes (zone, old_group, new_group, source, changed_at) VALUES (?,?,?,?,?)', [zone, current.group_name, group, source, time]);
        return { zone, from: current.group_name, to: group, source };
    }

    return {
        // groups: [{ name, zones }] as one bot sees them. Returns the confirmed changes.
        async reported(groups) {
            const seen = new Map();
            for (const { name, zones } of groups) {
                if (isOwner(name)) for (const zone of zones) seen.set(zone, seen.has(zone) ? null : String(name).slice(0, 96));
            }
            if (!seen.size) return [];
            const owners = new Map((await db.query('SELECT zone, group_name FROM zone_owners')).map(row => [Number(row.zone), row]));
            const changes = [], same = [];
            for (const [zone, group] of seen) {
                if (!group) continue; // two owners in one report
                const current = owners.get(zone), key = groupKey(group);
                if (current && groupKey(current.group_name) === key) { waiting.delete(zone); same.push(zone); continue; }
                if (current && waiting.get(zone)?.key !== key) { waiting.set(zone, { key, since: now() }); continue; }
                if (current && now() - waiting.get(zone).since < CONFIRM_MS) continue;
                const change = await setOwner(current, zone, group, 'scan', now());
                if (change) changes.push(change);
            }
            if (same.length) await db.query('UPDATE zone_owners SET seen_at=? WHERE zone IN (?)', [new Date(now()), same]);
            return changes;
        },
        // The winner holds the zone, whoever attacked. A result can arrive hours late; newer knowledge wins.
        async warEnded(zone, winner, startedAt) {
            const id = /^\D*(\d{1,4})\D*$/.exec(String(zone))?.[1];
            if (id === undefined || !isOwner(winner)) return null;
            const ended = Math.min(startedAt.getTime() + WAR_MS, now());
            const [current] = await db.execute('SELECT zone, group_name, seen_at FROM zone_owners WHERE zone=?', [Number(id)]);
            if (current && (groupKey(current.group_name) === groupKey(winner) || new Date(current.seen_at).getTime() > ended + 60000)) return null;
            return setOwner(current, Number(id), String(winner).trim().slice(0, 96), 'war', ended);
        }
    };
}

const like = text => `%${text.replace(/[\\%_]/g, '\\$&')}%`;

// group: part of a name. Totals count the changes of that group only.
async function zoneChanges(db, { days, group = '', zone = null, limit = 25, now = Date.now() }) {
    const from = new Date(now - days * 86400000);
    const where = `changed_at>=?${zone === null ? '' : ' AND zone=?'}${group ? ' AND (old_group LIKE ? OR new_group LIKE ?)' : ''}`;
    const values = [from, ...(zone === null ? [] : [zone]), ...(group ? [like(group), like(group)] : [])];
    const rows = await db.execute(`SELECT zone, old_group, new_group, source, changed_at FROM zone_changes WHERE ${where} ORDER BY changed_at DESC, id DESC LIMIT ${Math.floor(limit)}`, values);
    const [total] = await db.execute(`SELECT COUNT(*) AS changes, SUM(new_group LIKE ?) AS won, SUM(old_group LIKE ?) AS lost FROM zone_changes WHERE ${where}`, [like(group), like(group), ...values]);
    return { rows, changes: Number(total?.changes) || 0, won: Number(total?.won) || 0, lost: Number(total?.lost) || 0 };
}

module.exports = { createZoneHistory, zoneChanges, groupKey, CONFIRM_MS };

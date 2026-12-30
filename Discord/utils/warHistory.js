// Savas gecmisi: war_results (savas basina bir satir) + war_player_stats (kendi oyuncularimiz).
// Satir savas basinda acilir, kill list gelince tamamlanir; ayni sonucun tekrari satir cogaltmaz.
const SAME_WAR_MS = 5 * 60 * 1000;

// Kutunun iki cizgisi arasindaki satirlar: isim K A D DMG (bkz. client/src/KillListFormat.h).
function parseKillBox(box) {
    const [, rows = ''] = String(box || '').split(/^-{10,}[ \t]*$/m);
    return rows.split('\n').map(line => /^(.+?)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s*$/.exec(line.trim())).filter(Boolean)
        .map(([, player, kills, assists, deaths, damage]) => ({ player: player.slice(0, 64), kills: +kills, assists: +assists, deaths: +deaths, damage: +damage }));
}

// warId = <hwid>:<unix sn>:<tick>. Sonuc cevrimdisi kuyrukta saatlerce bekleyebilir; asil zaman budur.
function warStartedAt(warId, now) {
    const at = Number(String(warId).split(':')[1]) * 1000;
    return new Date(at > 1.5e12 && at <= now + SAME_WAR_MS ? at : Math.floor(now / 1000) * 1000);
}

function createWarHistory(db, now = Date.now) {
    // Ayni sunucuya bagli iki bot ayni savasi bildirir: yalnizca ilki sayilir.
    async function reportedByOtherBot(hwid, guildId, zone, startedAt, finished) {
        const rows = await db.execute(
            `SELECT war_id FROM war_results WHERE guild_id=? AND zone=? AND hwid<>? AND started_at BETWEEN ? AND ?${finished ? ' AND ended_at IS NOT NULL' : ''} LIMIT 1`,
            [guildId, zone, hwid, new Date(startedAt.getTime() - SAME_WAR_MS), new Date(startedAt.getTime() + SAME_WAR_MS)]);
        return rows.length > 0;
    }
    function describe(body) {
        const own = String(body.ownGroup || '').trim();
        const blue = String(body.blueName || '').trim();
        const ownBlue = own.toLowerCase() === blue.toLowerCase();
        return {
            own: own.slice(0, 96), enemy: (ownBlue ? String(body.redName || '').trim() : blue).slice(0, 96), ownBlue,
            zone: String(body.zone || '').trim().slice(0, 16), warId: String(body.warId).slice(0, 128),
            startedAt: warStartedAt(body.warId, now())
        };
    }
    return {
        // true: bu savas ilk kez goruldu, duyurulabilir.
        async start(hwid, guildId, body) {
            const war = describe(body);
            if (await reportedByOtherBot(hwid, guildId, war.zone, war.startedAt, false)) return false;
            const result = await db.execute(
                'INSERT IGNORE INTO war_results (hwid, war_id, guild_id, own_group, enemy_group, zone, started_at) VALUES (?,?,?,?,?,?,?)',
                [hwid, war.warId, guildId, war.own, war.enemy, war.zone, war.startedAt]);
            return result.affectedRows === 1;
        },
        async finish(hwid, guildId, body) {
            const war = describe(body);
            if (await reportedByOtherBot(hwid, guildId, war.zone, war.startedAt, true)) return false;
            const [ownKills, enemyKills] = war.ownBlue ? [body.blueKills, body.redKills] : [body.redKills, body.blueKills];
            await db.execute(
                `INSERT INTO war_results (hwid, war_id, guild_id, own_group, enemy_group, zone, started_at, ended_at, won, own_kills, enemy_kills, mvp)
                 VALUES (?,?,?,?,?,?,?,?,?,?,?,?)
                 ON DUPLICATE KEY UPDATE ended_at=VALUES(ended_at), won=VALUES(won), own_kills=VALUES(own_kills), enemy_kills=VALUES(enemy_kills), mvp=VALUES(mvp)`,
                [hwid, war.warId, guildId, war.own, war.enemy, war.zone, war.startedAt, new Date(now()), Number(body.won) === 1 ? 1 : 0,
                    Number(ownKills) || 0, Number(enemyKills) || 0, String(body.mvp || '').trim().slice(0, 64)]);
            const players = parseKillBox(war.ownBlue ? body.blueBox : body.redBox);
            if (players.length) {
                await db.query('INSERT IGNORE INTO war_player_stats (hwid, war_id, player, kills, assists, deaths, damage) VALUES ?',
                    [players.map(p => [hwid, war.warId, p.player, p.kills, p.assists, p.deaths, p.damage])]);
            }
            return true;
        }
    };
}

const SORTS = { kills: 'kills', kd: 'SUM(p.kills) / GREATEST(SUM(p.deaths), 1)', damage: 'damage', wars: 'wars' };

function since(days, now = Date.now()) { return new Date(now - days * 86400000); }

async function warSummary(db, guildId, days) {
    const from = since(days);
    const [total] = await db.execute(
        `SELECT COUNT(*) AS wars, SUM(won) AS wins, SUM(own_kills) AS kills, SUM(enemy_kills) AS deaths
         FROM war_results WHERE guild_id=? AND ended_at IS NOT NULL AND started_at>=?`, [guildId, from]);
    const recent = await db.execute(
        `SELECT enemy_group, zone, won, own_kills, enemy_kills, mvp, started_at
         FROM war_results WHERE guild_id=? AND ended_at IS NOT NULL AND started_at>=? ORDER BY started_at DESC LIMIT 10`, [guildId, from]);
    // SUM() DECIMAL doner, mysql2 onu metin olarak verir.
    return { wars: Number(total?.wars) || 0, wins: Number(total?.wins) || 0, kills: Number(total?.kills) || 0, deaths: Number(total?.deaths) || 0, recent };
}

// player verilirse yalnizca o oyuncu; sort=kd icin en az 3 savas aranir.
async function playerTotals(db, guildId, days, { sort = 'kills', player = '', limit = 15 } = {}) {
    const rows = await db.execute(
        `SELECT p.player AS player, COUNT(*) AS wars, SUM(r.won) AS wins, SUM(p.kills) AS kills, SUM(p.assists) AS assists,
                SUM(p.deaths) AS deaths, SUM(p.damage) AS damage, MAX(p.kills) AS best
         FROM war_player_stats p JOIN war_results r ON r.hwid=p.hwid AND r.war_id=p.war_id
         WHERE r.guild_id=? AND r.started_at>=?${player ? ' AND p.player=?' : ''}
         GROUP BY p.player${sort === 'kd' ? ' HAVING COUNT(*)>=3' : ''} ORDER BY ${SORTS[sort] || SORTS.kills} DESC, player LIMIT ${Math.max(1, Math.floor(limit))}`,
        player ? [guildId, since(days), player] : [guildId, since(days)]);
    return rows.map(row => Object.fromEntries(Object.entries(row).map(([key, value]) => [key, key === 'player' ? value : Number(value) || 0])));
}

const ratio = (kills, deaths) => (kills / Math.max(deaths, 1)).toFixed(2);

module.exports = { createWarHistory, parseKillBox, warStartedAt, warSummary, playerTotals, ratio, since };

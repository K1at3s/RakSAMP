const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const mysql = require('mysql2/promise');
const { migrateHwid } = require('./migrateHwid');
const { createWarResultDelivery } = require('./utils/warResultDelivery');

// Never read config.js: only an explicitly supplied test server is used.
async function main() {
    if (!process.env.TEST_MYSQL_URL) throw new Error('TEST_MYSQL_URL is required; use tests/Run-LocalMySql.ps1 for an isolated server.');
    const url = new URL(process.env.TEST_MYSQL_URL);
    if (!['127.0.0.1', 'localhost'].includes(url.hostname)) throw new Error('The integration server must be local.');
    const options = { host: url.hostname, port: Number(url.port || 3306), user: decodeURIComponent(url.username), password: decodeURIComponent(url.password), supportBigNumbers: true };
    const schema = 'raksamp_test_' + crypto.randomBytes(8).toString('hex');
    assert.match(schema, /^raksamp_test_[a-f0-9]+$/);
    const admin = await mysql.createConnection(options);
    let connection, pool;
    try {
        await admin.query(`CREATE DATABASE \`${schema}\` CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci`);
        const configPath = require.resolve('./config');
        require.cache[configPath] = { id: configPath, filename: configPath, loaded: true, exports: { MYSQL: { ...options, database: schema, connectionLimit: 8 } } };
        const db = require('./db');
        const { Guild, License } = require('./models');
        // Upgrade an actual pre-HWID log table, not just a freshly created schema.
        await admin.query(`CREATE TABLE \`${schema}\`.group_logs (
            id INT AUTO_INCREMENT PRIMARY KEY, actor_name VARCHAR(64), actor_acc BIGINT,
            target_name VARCHAR(64), target_acc BIGINT, old_rank VARCHAR(64), new_rank VARCHAR(64),
            reason VARCHAR(255), created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP)`);
        pool = await db.init();
        await db.init(); // Repeated startup must preserve data and tolerate existing columns.
        connection = await mysql.createConnection({ ...options, database: schema });
        const oldHwid = 'BURHAN-INTEGRATION';
        const newHwid = 'BURHAN2-' + 'A'.repeat(32) + '-' + 'B'.repeat(16);
        await License.create({ hwid: oldHwid, isApproved: true, welcomeEnabled: false, welcomeMessage: 'Merhaba' });
        await Guild.create({ guildId: 'test-guild', linkedHwids: [oldHwid, 'OTHER'], groupName: 'TestGroup' });
        await connection.execute('INSERT INTO welcome_per_user (hwid,target_name,custom_message) VALUES (?,?,?)', [oldHwid, 'Ali', 'Welcome']);
        await connection.execute('INSERT INTO group_logs (hwid,actor_name) VALUES (?,?)', [oldHwid, 'Ali']);
        await connection.execute('INSERT INTO bots (name,data) VALUES (?,?)', ['TestBot', JSON.stringify({ hwid: oldHwid })]);
        // Real JSON_CONTAINS, JSON_SET, transaction rollback and license settings.
        await migrateHwid(connection, oldHwid, newHwid);
        assert.equal((await License.findOne({ hwid: oldHwid })).isApproved, true);
        assert.equal(await License.findOne({ hwid: newHwid }), null);
        await migrateHwid(connection, oldHwid, newHwid, { apply: true });
        const license = await License.findOne({ hwid: newHwid });
        assert.equal(license.isApproved, true);
        assert.equal(license.welcomeEnabled, false);
        assert.equal(license.welcomeMessage, 'Merhaba');
        assert.deepEqual((await Guild.findOne({ guildId: 'test-guild' })).linkedHwids, [newHwid, 'OTHER']);
        assert.equal((await connection.execute('SELECT hwid FROM welcome_per_user'))[0][0].hwid, newHwid);
        assert.equal((await connection.execute('SELECT hwid FROM group_logs'))[0][0].hwid, newHwid);
        assert.equal(JSON.parse((await connection.execute('SELECT data FROM bots'))[0][0].data).hwid, newHwid);
        // A failure after updating the license must roll the entire transaction back.
        const rollbackOld = 'BURHAN-ROLLBACK';
        const rollbackNew = 'BURHAN2-' + 'C'.repeat(32) + '-' + 'D'.repeat(16);
        await License.create({ hwid: rollbackOld, isApproved: true });
        const failing = {
            beginTransaction: () => connection.beginTransaction(), commit: () => connection.commit(), rollback: () => connection.rollback(),
            execute(sql, values) { if (sql.startsWith('UPDATE welcome_per_user')) throw new Error('injected write failure'); return connection.execute(sql, values); }
        };
        await assert.rejects(() => migrateHwid(failing, rollbackOld, rollbackNew, { apply: true }), /injected/);
        assert.equal((await License.findOne({ hwid: rollbackOld })).isApproved, true);
        assert.equal(await License.findOne({ hwid: rollbackNew }), null);
        // Concurrent receipt reservations must grant sending permission only once.
        let sends = 0;
        const send = async allow => { if (allow) { sends++; await new Promise(resolve => setTimeout(resolve, 10)); } return 'test-channel'; };
        const delivery = createWarResultDelivery(db.execute);
        const results = await Promise.all(Array.from({ length: 24 }, () => delivery.deliver(newHwid, 'WAR-1', send)));
        assert(results.every(result => result.success));
        assert.equal(sends, 1);
        const restarted = createWarResultDelivery(db.execute);
        assert.equal((await restarted.deliver(newHwid, 'WAR-1', send)).duplicate, true);
        assert.equal(sends, 1);
        await delivery.deliver('OTHER', 'WAR-1', send);
        assert.equal(sends, 2);

        // War history: one row per war, two bots in one server count once, repeated results change nothing.
        const { createWarHistory, warSummary, playerTotals } = require('./utils/warHistory');
        const history = createWarHistory(db);
        const box = (...rows) => ['Name K A D DMG', '-'.repeat(38), ...rows, '-'.repeat(38), 'Total 1 1 1 1'].join('\n');
        const started = Math.floor(Date.now() / 1000) - 600;
        const war = (hwid, at, extra = {}) => ({ hwid, warId: `${hwid}:${at}:1`, ownGroup: 'Test', redName: 'Enemy', blueName: 'Test', zone: '7', won: 1,
            redKills: 5, blueKills: 9, mvp: 'Ali', redBox: box('Foe 5 0 9 100'), blueBox: box('Ali 7 1 2 900', 'Veli 2 0 3 200'), ...extra });
        assert.equal(await history.start('BOT-A', 'guild', war('BOT-A', started)), true);
        assert.equal(await history.start('BOT-A', 'guild', war('BOT-A', started)), false);
        assert.equal(await history.start('BOT-B', 'guild', war('BOT-B', started + 2)), false);
        assert.equal(await history.start('BOT-B', 'other-guild', war('BOT-B', started + 2)), true);
        assert.equal((await warSummary(db, 'guild', 30)).wars, 0, 'an unfinished war is not a result');
        assert.equal(await history.finish('BOT-A', 'guild', war('BOT-A', started)), true);
        assert.equal(await history.finish('BOT-A', 'guild', war('BOT-A', started)), true);
        assert.equal(await history.finish('BOT-B', 'guild', war('BOT-B', started + 2)), false);
        for (const n of [1, 2]) await history.finish('BOT-A', 'guild', war('BOT-A', started - n * 3600, { won: 0, redKills: 9, blueKills: 1, blueBox: box('Ali 1 0 9 50') }));
        const summary = await warSummary(db, 'guild', 30);
        assert.deepEqual([summary.wars, summary.wins, summary.kills, summary.deaths], [3, 1, 11, 23]);
        assert.equal(summary.recent[0].enemy_group, 'Enemy');
        assert.equal(Math.floor(summary.recent[0].started_at / 1000), started);
        const players = await playerTotals(db, 'guild', 30);
        assert.deepEqual(players.map(row => [row.player, row.wars, row.wins, row.kills, row.damage, row.best]), [['Ali', 3, 1, 9, 1000, 7], ['Veli', 1, 1, 2, 200, 2]]);
        assert.deepEqual((await playerTotals(db, 'guild', 30, { sort: 'kd' })).map(row => row.player), ['Ali']);
        for (const sort of ['damage', 'wars']) assert.equal((await playerTotals(db, 'guild', 30, { sort, player: 'ali' }))[0].player, 'Ali');

        // Member list: members who left disappear, unreadable activity stays unknown.
        const { saveRoster, readRoster } = require('./utils/memberActivity');
        const at = Date.now();
        await saveRoster(db, 'guild', [{ name: 'Ali', accountId: '5', lastActive: '9 days ago' }, { name: 'Veli', lastActive: '?' }], at - 5000);
        await saveRoster(db, 'guild', [{ name: 'Ali', accountId: '', lastActive: '10 days ago' }, { name: 'Can', lastActive: 'Online' }], at);
        assert.deepEqual((await readRoster(db, 'guild')).map(row => row.name), ['Ali', 'Can']);
        assert.equal((await db.execute("SELECT account_id FROM group_members WHERE name='Ali'"))[0].account_id, '5');

        // Zone owners: a scan counts after three minutes without contradiction, a war result at once.
        const { createZoneHistory, zoneChanges } = require('./utils/zoneHistory');
        let clock = new Date(2026, 5, 10, 20).getTime();
        const zones = createZoneHistory(db, () => clock);
        const scan = (...groups) => zones.reported(groups.map(([name, ...list]) => ({ name, zones: list })));
        const minutes = count => { clock += count * 60000; };
        assert.deepEqual(await scan(['Alpha', 1, 2], ['Beta', 3], ['Free', 4], ['Gamma']), []); // first sight is not a change
        minutes(1); assert.deepEqual(await scan(['Beta', 1]), []);
        minutes(1); assert.deepEqual(await scan(['alpha!', 1]), []); // a bot that still knows the old owner; same name written differently
        minutes(2); assert.deepEqual(await scan(['Beta', 1]), []);
        minutes(3); assert.deepEqual(await scan(['Beta', 1, 2], ['Gamma', 2]), [{ zone: 1, from: 'Alpha', to: 'Beta', source: 'scan' }]);
        minutes(1); assert.deepEqual(await scan(['Beta', 1], ['Free', 1]), []);
        const warBegan = new Date(clock);
        minutes(11); assert.deepEqual(await zones.warEnded('# 3', 'Alpha 100%_', warBegan), { zone: 3, from: 'Beta', to: 'Alpha 100%_', source: 'war' });
        assert.equal(await zones.warEnded('3', 'Alpha 100%_', warBegan), null); // the same result again
        assert.equal(await zones.warEnded('', 'Beta', warBegan), null);
        minutes(1); await scan(['Alpha 100%_', 3]);
        assert.equal(await zones.warEnded('3', 'Beta', warBegan), null); // an old result that arrives late
        assert.equal(await zones.warEnded('9', 'Beta', warBegan), null);
        assert.deepEqual((await db.query('SELECT zone, group_name FROM zone_owners ORDER BY zone')).map(row => `${row.zone} ${row.group_name}`), ['1 Beta', '2 Alpha', '3 Alpha 100%_', '9 Beta']);
        const log = options => zoneChanges(db, { days: 7, now: clock, ...options });
        assert.deepEqual((await log({})).rows.map(row => [row.zone, row.old_group, row.new_group, row.source]), [[3, 'Beta', 'Alpha 100%_', 'war'], [1, 'Alpha', 'Beta', 'scan']]);
        const beta = await log({ group: 'beta' });
        assert.deepEqual([beta.changes, beta.won, beta.lost, beta.rows.length], [2, 1, 1, 2]);
        assert.equal((await log({ group: '%_' })).changes, 1); // no wildcards from the user
        assert.equal((await log({ zone: 1 })).changes, 1);
        assert.equal((await log({ now: clock + 8 * 86400000 })).changes, 0);

        // Command log: the confirmed result replaces "sent", never the other way round.
        const { auditCommand, auditResult, pruneAudit } = require('./utils/commandAudit');
        const slash = { id: '1', guildId: 'guild', user: { id: '2', username: 'tester' }, commandName: 'grole', options: { data: [{ name: 'name', value: 'Ali' }] } };
        await auditCommand(slash, 'sent');
        await auditResult(slash, { type: 'grole', target: 'Ali', role: 'Member' }, 'succeeded', '');
        await auditCommand(slash, 'sent');
        await db.execute("INSERT INTO command_audit (id, guild_id, user_id, command, status, created_at) VALUES ('old','guild','2','pm','sent','2020-01-01')");
        await pruneAudit();
        assert.deepEqual((await db.execute('SELECT id, status FROM command_audit')).map(row => [row.id, row.status]), [['1', 'succeeded']]);

        // Weekly report: sent once per week and server, tried again when Discord was unreachable.
        const { createWeeklyReports, collect, render, dueWeek } = require('./utils/weeklyReport');
        const monday = Date.UTC(2026, 11, 28, 7), week = dueWeek(monday);
        for (const [id, own, extra] of [['weekly', 'Weekly', { zoneWarChannelId: 'c' }], ['weekly-off', 'Weekly', { zoneWarChannelId: 'c', weeklyReportEnabled: false }], ['weekly-empty', 'Nobody', { botCommandsChannelId: 'c' }], ['weekly-nowhere', 'Weekly', {}]])
            await Guild.create({ guildId: id, groupName: own, linkedHwids: [], ...extra });
        const wars = [['w0', week.from - 1000, 1, 'Foe'], ['w1', week.from, 1, 'Foe'], ['w2', week.to - 1000, 0, 'Foe'], ['w3', week.to, 1, 'Foe']];
        for (const [id, time, won, enemy] of wars) {
            await db.execute('INSERT INTO war_results (hwid, war_id, guild_id, own_group, enemy_group, zone, started_at, ended_at, won, own_kills, enemy_kills) VALUES (?,?,?,?,?,?,?,?,?,?,?)', ['W', id, 'weekly', 'Weekly', enemy, '5', new Date(time), new Date(time), won, 10, 4]);
            await db.execute('INSERT INTO war_player_stats (hwid, war_id, player, kills, assists, deaths, damage) VALUES (?,?,?,?,?,?,?)', ['W', id, 'Ali', 7, 1, 2, 900]);
        }
        await db.query('INSERT INTO zone_changes (zone, old_group, new_group, source, changed_at) VALUES ?', [[[5, 'Foe', 'WEEKLY', 'war', new Date(week.from)], [6, 'Weekly', 'Foe', 'scan', new Date(week.to - 1000)], [7, 'Weekly', 'Foe', 'scan', new Date(week.to)]]]);
        await saveRoster(db, 'weekly', [{ name: 'Ali', lastActive: 'Online' }, { name: 'Veli', lastActive: '20 days ago' }], monday);
        const report = await collect(db, await Guild.findOne({ guildId: 'weekly' }), week.from, week.to, monday);
        assert.deepEqual([report.week.total.wars, report.week.total.wins, report.before.wars, report.gained, report.lost, report.inactive, report.members], [2, 1, 1, [5], [6], ['Veli'], 2]);
        assert.deepEqual(report.players.map(row => [row.player, Number(row.wars), Number(row.kills)]), [['Ali', 2, 14]]);
        for (const tr of [true, false]) {
            const text = JSON.stringify(render(report, { groupName: 'Weekly' }, tr));
            assert.match(text, tr ? /21 Aralık – 27 Aralık[^]*2 savaş, 1 galibiyet \(%50\)[^]*Önceki hafta: 1 savaş[^]*14 öldürme[^]*Kaybedilen: 1 #6[^]*1\/2[^]*Veli/ : /21 December – 27 December[^]*2 wars, 1 won \(50%\)/);
        }
        // The web panel reads the same tables.
        {
            const http = require('node:http'), express = require('express');
            const { createPanel, parsePanelUrl } = require('./utils/panel');
            const { now: realNow } = Date;
            Date.now = () => monday + 86400000; // the rows above are from that week
            const app = express(), server = http.createServer(app);
            await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
            const site = parsePanelUrl(`http://127.0.0.1:${server.address().port}`);
            const panel = createPanel({ site, db, Guild, canManage: async () => true });
            app.use(express.json()); app.use('/panel', panel.router); app.use((error, req, res, next) => res.status(500).json({ error: error.message }));
            const token = panel.createLoginLink('weekly', { id: '7', username: 'Boss' }).split('=')[1];
            const post = (path, body, cookie = '') => fetch(`${site.origin}/panel/${path}`, { method: 'POST', body: JSON.stringify(body), headers: { origin: site.origin, 'content-type': 'application/json', cookie } });
            const cookie = (await post('login', { token })).headers.get('set-cookie').split(';')[0];
            const data = await (await fetch(`${site.origin}/panel/data?days=365`, { headers: { cookie } })).json();
            assert.equal(data.error, undefined);
            assert.deepEqual([data.wars.wars, data.players[0].player, data.rivals.rivals[0].name, data.members.length, data.owners.length > 0, data.changes.length > 0, data.audit[0].command], [4, 'Ali', 'Foe', 2, true, true, 'panel']);
            assert.equal((await post('settings', { key: 'warAlertEnabled', value: false }, cookie)).status, 200);
            assert.equal((await Guild.findOne({ guildId: 'weekly' })).warAlertEnabled, false);
            server.closeAllConnections(); server.close();
            Date.now = realNow;
        }

        let reachable = false, today = monday; const reports = [];
        const weekly = createWeeklyReports({ db, Guild, now: () => today, send: async (to, field) => { reports.push(`${to.guildId} ${field}`); return reachable ? 'c' : null; } });
        assert.equal(await weekly(), 0); reachable = true;
        assert.deepEqual([await weekly(), await weekly()], [1, 0]);
        assert.deepEqual(reports, ['weekly zoneWarChannelId', 'weekly zoneWarChannelId']);
        today += 2 * 86400000; assert.equal(await weekly(), 0);

        // The backup the backend makes by itself: a full dump with its checksum, and a readable reason on failure.
        const { runBackup, findMysqlBin, newestBackup } = require('./utils/dailyBackup');
        const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'raksamp-backup-'));
        try {
            const job = { mysql: { ...options, database: schema }, directory, keepDays: 14, mysqlBin: process.env.MYSQL_BIN || await findMysqlBin(db), timeout: 60000 };
            const file = await runBackup(job);
            const dump = fs.readFileSync(file);
            assert.ok(dump.includes('CREATE TABLE `group_members`') && dump.includes('INSERT INTO `group_members`') && /Dump completed/.test(dump.subarray(-200)));
            assert.equal(fs.readFileSync(`${file}.sha256`, 'utf8').split(' ')[0], crypto.createHash('sha256').update(dump).digest('hex'));
            assert.ok(newestBackup(directory, schema) > Date.now() - 60000);
            await assert.rejects(runBackup({ ...job, mysql: { ...job.mysql, port: 1 } }), /mysqldump failed/);
            assert.equal(fs.readdirSync(directory).length, 2);
        } finally { fs.rmSync(directory, { recursive: true }); }

        // New server settings survive a round trip.
        await Guild.create({ guildId: 'settings', linkedHwids: ['X'] });
        await Guild.findOneAndUpdate({ guildId: 'settings' }, { $set: { activeHwid: 'X', warAlertEnabled: false, warAlertRoleId: '9' } });
        const settings = await Guild.findOne({ guildId: 'settings' });
        assert.deepEqual([settings.activeHwid, settings.warAlertEnabled, settings.warAlertRoleId], ['X', false, '9']);
        console.log('Real MySQL: OK (war history, member list, command log, schema, JSON, HWID preview/apply/rollback, concurrent receipts, restart and bot isolation)');
    } finally {
        if (connection) await connection.end();
        if (pool) await pool.end();
        await admin.query(`DROP DATABASE IF EXISTS \`${schema}\``);
        await admin.end();
    }
}
main().catch(error => { console.error(error.message); process.exitCode = 1; });

process.env.DISCORD_BOT_TOKEN ||= 'selftest-placeholder';
process.env.RAKSAMP_AES_SECRET ||= 'selftest-only-secret-material-at-least-32-characters';
const assert = require('node:assert/strict');
const db = require('./db');
const { Guild, License } = require('./models');
const { parseKillBox, warStartedAt } = require('./utils/warHistory');
const { parseLastActive } = require('./utils/memberActivity');
const { createPresenceMonitor } = require('./utils/presenceMonitor');
const { describeOptions } = require('./utils/commandAudit');
const { getLinkedHwid } = require('./utils/permissions');
const { markOnline } = require('./utils/clientPresence');

const HWID = 'BURHAN2-' + 'C'.repeat(32) + '-' + '3'.repeat(16);
const DASH = '-'.repeat(38);
const box = (...rows) => ['Name                K    A    D    DMG', DASH, ...rows, DASH, 'Total              99   99   99  99999'].join('\n');
const guild = { guildId: 'g', linkedHwids: [HWID], lang: 'tr', groupName: 'Test', zoneWarChannelId: 'war', botCommandsChannelId: 'bot' };
const statements = [];
let rows = () => [];
Guild.findOne = async () => guild;
License.findOne = async () => ({ isApproved: true, deviceKeyId: null });
db.execute = async (sql, values) => {
    statements.push({ sql, values });
    if (sql.startsWith('SELECT guild_id FROM guilds')) return [{ guild_id: 'g' }];
    if (sql.startsWith('UPDATE licenses')) return { affectedRows: 1 };
    return rows(sql, values);
};
db.query = async (sql, values) => { statements.push({ sql, values }); return sql.startsWith('SELECT') ? rows(sql, values) : []; };
const { app, client, notifyPresence, connectDiscord } = require('./server');
const sent = [];
client.channels.fetch = async id => ({ id, send: async message => sent.push({ id, ...message }) });

(async () => {
    // Kill list box -> player rows; header, dashes and the total line are not players.
    assert.deepEqual(parseKillBox(box('Ali                 7    2    3   1540', '[TT]Bob             0    0   12      8')), [
        { player: 'Ali', kills: 7, assists: 2, deaths: 3, damage: 1540 }, { player: '[TT]Bob', kills: 0, assists: 0, deaths: 12, damage: 8 }]);
    assert.deepEqual(parseKillBox(box('(empty)')), []);
    assert.deepEqual(parseKillBox(undefined), []);
    const now = Date.UTC(2026, 11, 30, 12);
    assert.equal(+warStartedAt(`${HWID}:${now / 1000 - 7200}:55`, now), now - 7200000, 'a result delivered late keeps its own time');
    assert.equal(+warStartedAt('no-time', now), now);
    assert.equal(+warStartedAt(`${HWID}:${now / 1000 + 9999}:55`, now), now, 'a wrong clock must not create future wars');

    for (const [text, days] of [['Online', 0], ['Now', 0], ['2 days ago', 2], ['1 day, 6 hours ago', 1.25], ['3 weeks ago', 21], ['5 gün önce', 5], ['12 saat', 0.5], ['2026-12-28', 2.5], ['?', null], ['5 apples', null], ['', null]]) {
        assert.equal(parseLastActive(text, now), days, text);
    }

    // One message when a bot goes silent, one when it returns.
    let time = 0;
    const events = [];
    const lastSeen = new Map([['a', 0], ['b', 0]]);
    const check = createPresenceMonitor({ lastSeen, now: () => time, offlineMs: 100, notify: (hwid, event) => events.push([hwid, event.online]) });
    check(); time = 90; lastSeen.set('b', 90); check(); assert.deepEqual(events, []);
    time = 120; check(); check(); assert.deepEqual(events, [['a', false]]);
    lastSeen.set('a', 120); check(); check(); assert.deepEqual(events, [['a', false], ['a', true]]);

    // The audit log keeps commands, not private text.
    assert.equal(describeOptions('pm', [{ name: 'oyuncu', value: 'Ali' }, { name: 'mesaj', value: 'gizli' }]), 'oyuncu:Ali mesaj:…');
    assert.equal(describeOptions('send', [{ name: 'komut', value: '/login hunter2' }]), 'komut:/login …');
    assert.ok(!describeOptions('link', [{ name: 'hwid', value: HWID }]).includes(HWID));
    assert.equal(describeOptions('remote', [{ name: 'settings', options: [{ name: 'port', value: 7777 }] }]), 'settings port:7777');

    // Bot selection: chosen, else the first online one, else the first linked one.
    assert.equal(getLinkedHwid({ linkedHwids: ['x', 'y'] }), 'x');
    markOnline('y');
    assert.equal(getLinkedHwid({ linkedHwids: ['x', 'y'] }), 'y');
    assert.equal(getLinkedHwid({ linkedHwids: ['x', 'y'], activeHwid: 'x' }), 'x');
    assert.equal(getLinkedHwid({ linkedHwids: ['x', 'y'], activeHwid: 'gone' }), 'y');
    assert.equal(getLinkedHwid({ linkedHwids: [] }), null);

    const quiet = { log: console.log, error: console.error };
    console.log = console.error = () => {};
    const server = app.listen(0, '127.0.0.1');
    await new Promise(resolve => server.once('listening', resolve));
    try {
        const post = async (path, body, token) => {
            const response = await fetch(`http://127.0.0.1:${server.address().port}${path}`, { method: 'POST', body: JSON.stringify(body),
                headers: { 'content-type': 'application/json', ...(token ? { authorization: 'Bearer ' + token } : {}) } });
            return { status: response.status, body: await response.json() };
        };
        const { sessionToken } = (await post('/api/handshake', { hwid: HWID, deviceKey: 'c'.repeat(64) })).body;
        const war = { hwid: HWID, playerName: 'Bot', ownGroup: 'Test', redName: 'Test', blueName: 'Enemy', zone: '12', warId: `${HWID}:1:1` };
        let inserted = 1;
        rows = sql => sql.startsWith('INSERT IGNORE INTO war_results') ? { affectedRows: inserted } : [];
        assert.equal((await post('/api/war/start', { ...war, ownGroup: 'Other' }, sessionToken)).status, 409);
        assert.equal((await post('/api/war/start', war, sessionToken)).body.announced, true);
        assert.equal(sent[0].id, 'war');
        assert.equal(sent[0].content, undefined, 'no mention unless a role was chosen');
        assert.match(sent[0].embeds[0].data.description, /Test.*Enemy[^]*#12/);
        inserted = 0;
        assert.equal((await post('/api/war/start', war, sessionToken)).body.duplicate, true);
        inserted = 1; guild.warAlertRoleId = 'role';
        await post('/api/war/start', war, sessionToken);
        assert.equal(sent[1].content, '<@&role>');
        assert.deepEqual(sent[1].allowedMentions, { roles: ['role'] });
        guild.warAlertEnabled = false;
        await post('/api/war/start', war, sessionToken);
        rows = () => [{ war_id: 'reported by another bot' }];
        guild.warAlertEnabled = true;
        assert.equal((await post('/api/war/start', war, sessionToken)).body.duplicate, true);
        assert.equal(sent.length, 2);

        rows = () => [{ name: 'MyBot' }];
        await notifyPresence(HWID, { online: false, since: now, minutes: 2 });
        await notifyPresence(HWID, { online: true, since: now, minutes: 7 });
        assert.match(sent[2].content, /MyBot.*yanıt vermiyor/);
        assert.match(sent[3].content, /MyBot.*7 dk/);

        // A zone that changed hands is announced once it is confirmed, and only to the groups it concerns.
        rows = sql => sql.startsWith('SELECT zone, group_name FROM zone_owners') ? [{ zone: 7, group_name: 'Test' }, { zone: 8, group_name: 'Third' }, { zone: 9, group_name: 'Enemy' }]
            : sql.startsWith('SELECT guild_id, group_name') ? [{ guild_id: 'g', group_name: 'TEST' }] : sql.startsWith('UPDATE') ? { affectedRows: 1 } : [];
        const push = async () => { await post('/api/groups', { groups: [{ name: 'Enemy', zones: [7, 8] }, { name: 'Test', zones: [9] }] }, sessionToken); await new Promise(resolve => setTimeout(resolve, 50)); };
        const { now: realNow } = Date;
        await push();
        assert.equal(sent.length, 4);
        Date.now = () => realNow() + 4 * 60000;
        try { await push(); } finally { Date.now = realNow; }
        assert.equal(sent.length, 5);
        assert.equal(sent[4].id, 'war');
        assert.match(sent[4].content, /#7\*\* artık bizde değil.*Enemy[^]*#9\*\* artık bizde \(/);
        assert.doesNotMatch(sent[4].content, /#8/);
    } finally { server.closeAllConnections(); server.close(); Object.assign(console, quiet); }

    // Every new command renders in both languages, with data and without.
    const reply = async (name, lang, options = {}, data = () => []) => {
        guild.lang = lang; rows = data;
        const messages = [];
        await require('./commands/' + name).execute({
            guildId: 'g', locale: 'en-US', user: { id: 'u' }, member: { permissions: { has: () => true } }, memberPermissions: { has: () => true },
            options: { getInteger: key => options[key] ?? null, getString: key => options[key] ?? null, getBoolean: () => null, getUser: () => null, getRole: () => null },
            reply: async value => messages.push(value), deferReply: async () => {}, editReply: async value => messages.push(value)
        });
        assert.equal(messages.length, 1, name);
        return JSON.stringify(messages[0]);
    };
    const player = { player: 'Ali', wars: 4, wins: '3', kills: '20', assists: '5', deaths: '0', damage: '9000', best: 9 };
    const old = new Date(Date.now() - 10.5 * 86400000);
    for (const lang of ['tr', 'en']) {
        assert.match(await reply('help', lang), lang === 'tr' ? /savasgecmisi/ : /warstats/);
        assert.match(await reply('warstats', lang), lang === 'tr' ? /kayıtlı savaş yok/ : /No recorded war/);
        assert.match(await reply('warstats', lang, { player: 'Ali' }, () => [player]), /20 \/ 5 \/ 0/);
        assert.match(await reply('warstats', lang, {}, sql => sql.includes('COUNT(*)') ? [{ wars: 4, wins: '3', kills: '50', deaths: '40' }]
            : [{ enemy_group: 'Enemy', zone: '12', won: 1, own_kills: 20, enemy_kills: 9, mvp: 'Ali', started_at: old }]), /%75[^]*50 : 40/);
        assert.match(await reply('leaderboard', lang, { sort: 'kd' }, () => [player]), /Ali[^]*20\.00/);
        assert.match(await reply('activity', lang, {}, sql => sql.includes('group_members')
            ? [{ name: 'Ali', rank_name: 'Boss', last_active: '10 days ago', last_active_at: old, updated_at: new Date() }, { name: 'Veli', last_active: 'garip', last_active_at: null, updated_at: new Date() }]
            : [player]), lang === 'tr' ? /Ali.*10 gün · 4 savaş[^]*Veli \(garip\)/ : /Ali.*10 days · 4 wars/);
        assert.match(await reply('activity', lang), /gmembers/);
        assert.match(await reply('bots', lang, {}, () => [{ name: 'MyBot', hwid: HWID }]), /MyBot/);
        assert.match(await reply('audit', lang, {}, () => [{ user_id: '5', command: 'grole', detail: 'Ali → Co-Leader', status: 'failed:member_not_found', created_at: new Date() }]), /<@5>.*member_not_found/);
        assert.match(await reply('weeklyreport', lang), lang === 'tr' ? /açık[^]*Kayıtlı savaş yok/ : /is \*\*on[^]*No recorded war/);
        assert.match(await reply('rivals', lang), lang === 'tr' ? /kayıtlı savaş yok/ : /No recorded war/);
        const fights = [['Enemy', 1, '12', 19], ['ENEMY', 0, '12', 19], ['Enemy', 1, '4', 23], ['Other', 0, '4', 19]].map(([enemy_group, won, zone, hour]) =>
            ({ enemy_group, won, zone, own_kills: 10, enemy_kills: 5, started_at: new Date(Date.UTC(2026, 5, 10, hour, 30)) }));
        const rivals = await reply('rivals', lang, {}, () => fights);
        assert.match(rivals, /\*\*Enemy\*\* — 2\/3[^]*%67[^]*K\/D 2\.00[^]*Other\*\* — 0\/1/);
        assert.match(rivals, lang === 'tr' ? /22:00–23:00 — 3 savaş, %33[^]*02:00–03:00[^]*Çar — 3 savaş[^]*Per — 1 savaş/ : /22:00–23:00 — 3 wars, %33[^]*Wed — 3 wars/); // 23:30 UTC is the next day in Turkey
        assert.match(await reply('rivals', lang, { group: 'oth' }, () => fights), /Other[^]*#4 — 1/);
        assert.match(await reply('zonelog', lang), lang === 'tr' ? /kayıtlı değişiklik yok/ : /No recorded change/);
        assert.match(await reply('zonelog', lang, { zone: 0 }, sql => sql.includes('zone_owners') ? [{ group_name: 'Enemy', seen_at: old }]
            : sql.includes('COUNT(*)') ? [{ changes: 30, won: '4', lost: '1' }] : [{ zone: 0, old_group: 'Enemy', new_group: 'Test', source: 'war', changed_at: old }]),
            lang === 'tr' ? /#0[^]*sahibi: \*\*Enemy[^]*🟢[^]*Enemy → \*\*Test\*\* ⚔️[^]*29 eski/ : /owner: \*\*Enemy[^]*29 older/);
        assert.match(await reply('waralert', lang), lang === 'tr' ? /açık/ : /is \*\*on/);
    }
    // The bot logs in once, as soon as Discord answers; a refused token is not tried again.
    {
        const { login } = client, { error } = console; let logins = 0; const waits = [], answers = [new Error('offline'), new Error('offline'), null];
        client.login = async () => { logins++; }; console.error = () => {};
        await connectDiscord(async () => { const answer = answers.shift(); if (answer) throw answer; }, async ms => { waits.push(ms); });
        assert.deepStrictEqual([logins, waits], [1, [5000, 10000]]);
        await connectDiscord(async () => { throw Object.assign(new Error('401'), { status: 401 }); }, async () => assert.fail('waited with a refused token'));
        assert.strictEqual(logins, 1);
        client.login = login; console.error = error;
    }
    // Weekly report: Monday 10:00 to Tuesday 10:00 in Turkey, about Monday to Sunday.
    {
        const { dueWeek } = require('./utils/weeklyReport');
        const utc = (...parts) => Date.UTC(2026, 11, ...parts); // 28 December 2026 is a Monday
        assert.equal(dueWeek(utc(28, 6, 59)), null);
        assert.deepEqual(dueWeek(utc(28, 7)), { from: utc(20, 21), to: utc(27, 21), key: '2026-12-28' });
        assert.equal(dueWeek(utc(29, 6, 59)).key, '2026-12-28');
        assert.equal(dueWeek(utc(29, 7)), null);
        assert.equal(dueWeek(utc(27, 23)), null); // already Monday in Turkey, but before 10:00
    }
    // Daily backup: due once a day, made up for when missed, one notice per streak of failures.
    {
        const fs = require('node:fs'), os = require('node:os'), path = require('node:path');
        const { createDailyBackup, lastDue } = require('./utils/dailyBackup');
        const directory = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'raksamp-backup-')), 'backups');
        const at = (day, hour, minute = 0) => new Date(2026, 5, day, hour, minute).getTime();
        assert.strictEqual(lastDue(4, at(10, 4)), at(10, 4)); assert.strictEqual(lastDue(4, at(10, 3, 59)), at(9, 4)); assert.strictEqual(lastDue(23, at(1, 1)), new Date(2026, 4, 31, 23).getTime());
        let clock = at(10, 12), broken = false, runs = 0; const notices = [];
        const save = name => { fs.mkdirSync(directory, { recursive: true }); fs.writeFileSync(path.join(directory, name), 'x'); fs.utimesSync(path.join(directory, name), clock / 1000, clock / 1000); };
        const check = createDailyBackup({ hour: 4, directory, database: 'raksamp', now: () => clock, notify: async ok => notices.push(ok), run: async () => {
            runs++; await new Promise(setImmediate);
            if (broken) throw new Error('selftest failure');
            save(`raksamp-202606${String(new Date(clock).getDate()).padStart(2, '0')}T0400000${String(runs).padStart(2, '0')}Z.sql`); return 'x';
        } });
        assert.deepStrictEqual(await Promise.all([check(), check()]), [true, false]); // no folder yet; never two at once
        assert.strictEqual(await check(), false);
        clock = at(11, 3, 59); assert.strictEqual(await check(), false);
        save('raksamp_oasis-20260611T040000000Z.sql'); save('raksamp-20260611T040000000Z.sql.partial'); // not backups of this database
        const { error } = console; console.error = () => {};
        clock = at(11, 4); broken = true; assert.strictEqual(await check(), false);
        clock = at(11, 4, 50); assert.strictEqual(await check(), false); assert.strictEqual(runs, 2);
        clock = at(11, 5, 1); assert.strictEqual(await check(), false); assert.strictEqual(runs, 3); assert.deepStrictEqual(notices, [false]);
        console.error = error;
        clock = at(11, 7); broken = false; assert.strictEqual(await check(), true); assert.deepStrictEqual(notices, [false, true]);
        clock = at(14, 1); assert.strictEqual(await check(), true); assert.strictEqual(await check(), false);
        fs.rmSync(path.dirname(directory), { recursive: true });
    }
    console.log('Features: OK — war history, start alert, bot selection, offline notice, activity report, audit privacy, TR/EN replies.');
    process.exit(0); // discord.js keeps timers alive
})().catch(error => { console.log = console.info; console.info(error); process.exit(1); });

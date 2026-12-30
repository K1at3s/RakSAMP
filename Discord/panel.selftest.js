process.env.DISCORD_BOT_TOKEN ||= 'selftest-placeholder';
process.env.RAKSAMP_AES_SECRET ||= 'selftest-only-secret-material-at-least-32-characters';
process.env.PANEL_URL = 'http://localhost:3001';
const assert = require('node:assert/strict');
const express = require('express');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const db = require('./db');
const { markOnline } = require('./utils/clientPresence');
const { parsePanelUrl, createPanel, setPanel } = require('./utils/panel');

const HWID = 'BURHAN2-' + 'E'.repeat(32) + '-' + '5'.repeat(16), OTHER = 'BURHAN2-' + 'F'.repeat(32) + '-' + '6'.repeat(16);
const guilds = new Map([
    ['g', { guildId: 'g', groupName: 'Test', lang: 'tr', linkedHwids: [HWID, OTHER], warAlertEnabled: true, weeklyReportEnabled: false, groupChatEnabled: false, activeHwid: null }],
    ['h', { guildId: 'h', groupName: 'Rival', lang: 'en', linkedHwids: ['SECRET-OF-H'] }]
]);
const audit = [], asked = [];
db.execute = db.query = async (sql, values = []) => {
    asked.push(values);
    if (sql.startsWith('INSERT INTO command_audit')) audit.push(values);
    if (sql.startsWith('SELECT name, hwid')) return [{ name: 'MyBot', hwid: HWID }];
    if (sql.startsWith('SELECT player') || sql.includes('p.player AS player')) return [{ player: '<img src=x>', wars: 1, wins: '1', kills: '3', assists: '0', deaths: '1', damage: '10', best: 3 }];
    return [];
};
const Guild = {
    findOne: async ({ guildId }) => guilds.get(guildId) || null,
    findOneAndUpdate: async ({ guildId }, { $set }) => Object.assign(guilds.get(guildId), $set)
};

(async () => {
    for (const bad of ['panel', 'http://example.test:3001', 'https://a.test/x', 'https://user:pw@a.test', 'https://a.test/?q', 'ftp://localhost']) assert.throws(() => parsePanelUrl(bad), /Invalid PANEL_URL/, bad);
    assert.equal(parsePanelUrl(''), null);
    assert.deepEqual(parsePanelUrl('https://A.test:443/'), { origin: 'https://a.test', host: 'a.test', secure: true });

    let clock = Date.now(), manages = true;
    const canManage = async (guildId, userId) => { if (manages === null) throw new Error('Discord is unreachable'); return manages && userId === 'boss'; };
    const app = express();
    app.use(express.json());
    const server = app.listen(0, '127.0.0.1');
    await new Promise(resolve => server.once('listening', resolve));
    const { port } = server.address(), site = parsePanelUrl(`http://127.0.0.1:${port}`);
    const panel = createPanel({ site, db, Guild, canManage, now: () => clock });
    app.use('/panel', panel.router);
    app.use((err, req, res, next) => res.status(503).json({ success: false }));

    const send = (method, target, { body, cookie, headers = {} } = {}) => new Promise((resolve, reject) => {
        const request = http.request({ host: '127.0.0.1', port, method, path: target, agent: false, headers: {
            ...(method === 'POST' ? { origin: site.origin, 'content-type': 'application/json' } : {}), ...(cookie ? { cookie } : {}), ...headers } }, response => {
            const chunks = [];
            response.on('data', chunk => chunks.push(chunk)).on('end', () => {
                const text = Buffer.concat(chunks).toString();
                let json = null;
                try { json = JSON.parse(text); } catch { /* a page */ }
                resolve({ status: response.statusCode, headers: response.headers, text, json });
            });
        });
        request.on('error', reject).end(body === undefined ? undefined : JSON.stringify(body));
    });
    const tokenOf = link => { assert.ok(link.startsWith(`${site.origin}/panel/#login=`)); return link.split('#login=')[1]; };
    const login = async token => { const answer = await send('POST', '/panel/login', { body: { token } }); return { ...answer, cookie: answer.headers['set-cookie']?.[0].split(';')[0] }; };
    const boss = { id: 'boss', username: 'Boss' };

    // The page itself holds no data and loads nothing from elsewhere.
    assert.equal((await send('GET', '/panel')).headers.location, '/panel/');
    for (const name of ['', 'app.js', 'style.css']) {
        const page = await send('GET', '/panel/' + name);
        assert.equal(page.status, 200);
        assert.match(page.headers['content-security-policy'], /default-src 'none'.*frame-ancestors 'none'/);
        assert.equal(page.headers['cache-control'], 'no-store');
        assert.doesNotMatch(page.text, /https?:\/\//);
    }
    assert.doesNotMatch(fs.readFileSync(path.join(__dirname, 'panel', 'app.js'), 'utf8'), /innerHTML|insertAdjacentHTML|document\.write|eval\(/);

    // Nothing without a session; a link works once, for five minutes, and only for a manager.
    for (const [method, target] of [['GET', '/panel/data'], ['POST', '/panel/settings'], ['POST', '/panel/logout'], ['GET', '/panel/server.js'], ['GET', '/panel/..%2f.env']])
        assert.equal((await send(method, target, { cookie: 'raksamp-panel=guess' })).status, 401, target);
    const first = tokenOf(panel.createLoginLink('g', boss)), second = tokenOf(panel.createLoginLink('g', boss));
    assert.notEqual(first, second);
    assert.equal((await login(first)).status, 401, 'an older link is replaced');
    const session = await login(second);
    assert.equal(session.status, 200);
    assert.match(session.headers['set-cookie'][0], /; HttpOnly; SameSite=Strict$/);
    assert.equal((await login(second)).status, 401);
    const late = tokenOf(panel.createLoginLink('g', boss));
    clock += 5 * 60000;
    assert.equal((await login(late)).status, 401);
    assert.equal((await login(tokenOf(panel.createLoginLink('g', { id: 'member', username: 'x' })))).status, 401);
    assert.equal((await login({ toString: 1 })).status, 401);

    // Data: only this server, and never a whole HWID.
    const { cookie } = session;
    markOnline(HWID);
    const data = await send('GET', '/panel/data?days=7&guildId=h', { cookie });
    assert.equal(data.status, 200);
    assert.deepEqual([data.json.group, data.json.days, data.json.user, data.json.lang], ['Test', 7, 'Boss', 'tr']);
    assert.deepEqual(data.json.bots.map(bot => [bot.name, bot.online, bot.receives]), [['MyBot', true, true], ['BURHAN2-FFFF…6666', false, false]]);
    assert.deepEqual(data.json.settings, { warAlertEnabled: true, weeklyReportEnabled: false, groupChatEnabled: false, lang: 'tr', bot: '' });
    assert.ok(!data.text.includes(HWID) && !data.text.includes(OTHER) && !data.text.includes('SECRET'));
    assert.ok(!asked.flat().includes('h'));
    assert.equal((await send('GET', '/panel/data?days=99999', { cookie })).json.days, 30);

    // Changes: from this page only, and only the listed settings.
    const change = (body, headers) => send('POST', '/panel/settings', { cookie, body, headers });
    assert.equal((await change({ key: 'lang', value: 'en' }, { origin: 'https://evil.test' })).status, 403);
    assert.equal((await change({ key: 'lang', value: 'en' }, { origin: 'null' })).status, 403);
    assert.equal((await change({ key: 'lang', value: 'en' }, { 'content-type': 'text/plain' })).status, 403);
    assert.equal((await change({ key: 'lang', value: 'en' }, { host: 'evil.test' })).status, 421);
    assert.equal((await send('GET', '/panel/data', { cookie, headers: { host: `evil.test:${port}` } })).status, 421);
    assert.equal((await send('DELETE', '/panel/settings', { cookie })).status, 403);
    for (const body of [{ key: 'linkedHwids', value: [] }, { key: 'groupName', value: 'x' }, { key: 'warAlertEnabled', value: 'yes' }, { key: 'lang', value: 'de' }, { key: 'bot', value: HWID }, { key: '__proto__', value: true }, {}])
        assert.equal((await change(body)).status, 400, JSON.stringify(body));
    assert.equal(guilds.get('g').lang, 'tr');
    audit.length = 0;
    assert.equal((await change({ key: 'warAlertEnabled', value: false })).status, 200);
    assert.equal((await change({ key: 'bot', value: data.json.bots[1].id })).status, 200);
    assert.deepEqual([guilds.get('g').warAlertEnabled, guilds.get('g').activeHwid], [false, OTHER]);
    assert.equal((await change({ key: 'bot', value: '' })).status, 200);
    assert.equal(guilds.get('g').activeHwid, null);
    assert.deepEqual(audit.map(row => [row[1], row[2], row[4], row[5]]), [['g', 'boss', 'panel', 'warAlertEnabled: false'], ['g', 'boss', 'panel', 'bot: BURHAN2-FFFF…6666'], ['g', 'boss', 'panel', 'bot: auto']]);
    assert.ok(audit.every(row => row[0].length <= 32));

    // Discord decides again every minute; when it cannot be asked nothing is shown.
    manages = null; clock += 60000;
    assert.equal((await send('GET', '/panel/data', { cookie })).status, 503);
    manages = true;
    assert.equal((await send('GET', '/panel/data', { cookie })).status, 200);
    manages = false;
    assert.equal((await send('GET', '/panel/data', { cookie })).status, 200, 'asked less than a minute ago');
    clock += 60000;
    assert.equal((await send('GET', '/panel/data', { cookie })).status, 401);
    manages = true;
    assert.equal((await send('GET', '/panel/data', { cookie })).status, 401, 'the session is gone for good');

    const again = await login(tokenOf(panel.createLoginLink('g', boss)));
    assert.equal((await send('GET', '/panel/nothing', { cookie: again.cookie })).status, 404);
    assert.equal((await send('POST', '/panel/logout', { cookie: again.cookie, body: {} })).status, 200);
    assert.equal((await send('GET', '/panel/data', { cookie: again.cookie })).status, 401);
    let refused = 0;
    for (let i = 0; i < 12; i++) if ((await login('guess')).status === 429) refused++;
    assert.ok(refused >= 2);

    // Behind HTTPS the cookie is bound to the host and never sent in plain text.
    const secure = createPanel({ site: { origin: site.origin, host: site.host, secure: true }, db, Guild, canManage });
    app.use('/secure', secure.router);
    const answer = await send('POST', '/secure/login', { body: { token: tokenOf(secure.createLoginLink('g', boss)) } });
    assert.match(answer.headers['set-cookie']?.[0] || '', /^__Host-raksamp-panel=.*Path=\/;.*HttpOnly; Secure; SameSite=Strict$/);

    // The real server: mounted next to the client API, which still asks for its own session.
    const { getPanel } = require('./utils/panel'), backend = require('./server').app.listen(0, '127.0.0.1');
    await new Promise(resolve => backend.once('listening', resolve));
    const visit = target => new Promise((resolve, reject) => http.get({ host: '127.0.0.1', port: backend.address().port, path: target, agent: false, headers: { host: 'localhost:3001' } }, response => { response.resume(); resolve(response.statusCode); }).on('error', reject));
    assert.ok(getPanel());
    assert.deepEqual([await visit('/panel/'), await visit('/panel/data'), await visit('/api/groups')], [200, 401, 401]);
    backend.close();
    setPanel(null);

    // /panel on Discord
    const command = async (allowed, lang = 'tr') => {
        const messages = [];
        await require('./commands/panel').execute({ guildId: 'g', user: boss, botTranslator: (tr, en) => lang === 'tr' ? tr : en, memberPermissions: { has: () => allowed }, reply: async message => messages.push(message) });
        assert.equal(messages[0].ephemeral, true);
        return messages[0].content;
    };
    assert.match(await command(true), /Web paneli kapalı/);
    setPanel(panel);
    assert.match(await command(true, 'en'), /#login=[\w-]{43}>\)/);
    assert.doesNotMatch(await command(false), /login/);

    server.closeAllConnections?.();
    console.log('Panel: OK — one-time login, manager only, own server only, no cross-site requests, setting list, audit, logout.');
    process.exit(0);
})().catch(err => { console.error(err); process.exit(1); });

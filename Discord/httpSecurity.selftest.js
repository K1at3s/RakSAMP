process.env.DISCORD_BOT_TOKEN ||= 'selftest-placeholder';
process.env.RAKSAMP_AES_SECRET ||= 'selftest-only-secret-material-at-least-32-characters';
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const db = require('./db');
const { Guild, License } = require('./models');
const { createClientAuth, deviceKeyId, maskHwid, TOKEN_TTL_MS } = require('./utils/clientAuth');
const { hasGroupPermission } = require('./utils/permissions');

const HWID_A = 'BURHAN2-' + 'A'.repeat(32) + '-' + '1'.repeat(16);
const HWID_B = 'BURHAN2-' + 'B'.repeat(32) + '-' + '2'.repeat(16);
const KEY_A = 'a'.repeat(64);
const KEY_B = 'b'.repeat(64);

// In-memory licenses and guild links behind the real Express app; no Discord or MySQL connection.
const licenses = new Map();
let guilds = [];
let offline = false;
const down = () => { if (offline) throw Object.assign(new Error('connect ECONNREFUSED'), { code: 'ECONNREFUSED' }); };
License.findOne = async ({ hwid }) => { down(); return licenses.get(hwid) || null; };
License.create = async doc => { down(); licenses.set(doc.hwid, { ...doc, save: async () => {} }); return licenses.get(doc.hwid); };
Guild.findOne = async ({ guildId }) => { down(); return guilds.find(guild => guild.guildId === guildId) || null; };
Guild.create = async doc => ({ linkedHwids: [], ...doc });
db.execute = async (sql, values) => {
    down();
    if (sql.startsWith('UPDATE licenses SET device_key_id')) {
        const license = licenses.get(values[1]);
        if (!license || license.deviceKeyId) return { affectedRows: 0 };
        license.deviceKeyId = values[0];
        return { affectedRows: 1 };
    }
    if (sql.startsWith('SELECT guild_id FROM guilds')) return guilds.filter(guild => guild.linkedHwids.includes(values[0])).map(guild => ({ guild_id: guild.guildId }));
    return [];
};
db.query = async () => { down(); return []; };

const { app, client } = require('./server');
const { buildRemoteReport } = require('./commands/remote');
const { setPendingInteraction, getPendingInteraction } = require('./utils/pendingReplies');
const { drainCommands } = require('./utils/commandOutbox');
const notifications = [];
client.guilds.fetch = async () => { notifications.push('license'); return null; };

(async () => {
    const quiet = { log: console.log, error: console.error };
    console.log = () => {};
    console.error = () => {};
    const server = app.listen(0, '127.0.0.1');
    await new Promise(resolve => server.once('listening', resolve));
    const base = `http://127.0.0.1:${server.address().port}`;
    const call = async (method, path, { token, body, raw } = {}) => {
        const response = await fetch(base + path, {
            method,
            headers: { ...(token ? { authorization: 'Bearer ' + token } : {}), ...(body || raw ? { 'content-type': 'application/json' } : {}) },
            body: raw || (body ? JSON.stringify(body) : undefined)
        });
        return { status: response.status, body: await response.json() };
    };
    const handshake = (hwid, deviceKey) => call('POST', '/api/handshake', { body: { hwid, deviceKey } });

    try {
        // Handshake: format, outdated client, unknown device, first-use binding, stolen HWID.
        assert.equal((await handshake('x', KEY_A)).status, 400);
        assert.equal((await handshake({ $ne: 1 }, KEY_A)).status, 400);
        assert.equal((await handshake(HWID_A)).body.errorCode, 'CLIENT_OUTDATED');
        assert.equal((await handshake(HWID_A, KEY_A)).body.errorCode, 'NOT_APPROVED');
        assert.equal(licenses.get(HWID_A).isApproved, false);
        await handshake(HWID_A, KEY_A);
        await new Promise(resolve => setTimeout(resolve, 20));
        assert.equal(notifications.length, 1, 'a retry must not repeat the owner notification');
        licenses.get(HWID_A).isApproved = true;
        const session = await handshake(HWID_A, KEY_A);
        assert.equal(session.status, 200);
        assert.equal(licenses.get(HWID_A).deviceKeyId, deviceKeyId(KEY_A));
        assert.equal((await handshake(HWID_A, KEY_B)).body.errorCode, 'DEVICE_KEY_CHANGED');
        assert.equal(licenses.get(HWID_A).isApproved, true, 'a wrong key must not revoke the real device');
        const token = session.body.sessionToken;

        // Every registered route except the handshake refuses a request without a session.
        const routes = app._router.stack.filter(layer => layer.route).flatMap(layer =>
            Object.keys(layer.route.methods).map(method => [method.toUpperCase(), layer.route.path]));
        assert.ok(routes.length > 30);
        for (const [method, path] of routes) {
            if (path === '/api/handshake') continue;
            assert.equal((await call(method, `${path}?hwid=${HWID_A}`, method === 'POST' ? { body: { hwid: HWID_A } } : {})).status, 401, path);
        }
        const [payload, signature] = token.split('.');
        const forged = Buffer.from(JSON.stringify({ hwid: HWID_B, keyId: deviceKeyId(KEY_A), at: Date.now() })).toString('base64url');
        for (const bad of ['x', payload, `${forged}.${signature}`, `${payload}.${signature.slice(0, -2)}AA`, `${token}.x`]) {
            assert.equal((await call('GET', '/api/groups', { token: bad })).status, 401);
        }

        // A valid session acts only for its own device, whatever the request says.
        assert.equal((await call('GET', `/api/command/poll?hwid=${HWID_B}`, { token })).body.errorCode, 'HWID_MISMATCH');
        assert.equal((await call('POST', '/api/groupchat/toggle', { token, body: { hwid: HWID_B } })).status, 403);
        assert.deepEqual((await call('GET', '/api/command/poll', { token })).body, { commands: [] });
        guilds = [{ guildId: '1', linkedHwids: [HWID_A], lang: 'tr', groupChatEnabled: false, save: async () => {} },
            { guildId: '2', linkedHwids: [HWID_B], lang: 'en', groupChatEnabled: false, save: async () => {} }];
        await call('POST', '/api/groupchat/toggle', { token, body: { groupId: '2' } });
        assert.deepEqual(guilds.map(guild => guild.groupChatEnabled), [true, false], 'groupId from the body must be ignored');
        client.guilds.cache.set('2', {});
        assert.equal((await call('POST', '/api/guildid', { token, body: { guildId: '2' } })).body.errorCode, 'ALREADY_LINKED');
        assert.equal((await call('POST', '/api/guildid', { token, body: { guildId: '999' } })).body.errorCode, 'UNKNOWN_GUILD');
        for (const path of ['/api/grole', '/api/grank']) assert.equal((await call('POST', path, { token, body: { target: 'x', role: 'co', rank: 'x' } })).status, 404);
        assert.deepEqual(drainCommands(HWID_A), []);

        // A remote report reaches only the person who asked that device.
        const replies = [];
        setPendingInteraction('ask', { guildId: '1', remoteHwid: HWID_A, editReply: async value => replies.push(value) });
        setPendingInteraction('other', { guildId: '2', remoteHwid: HWID_B, editReply: async value => replies.push(value) });
        assert.equal((await call('POST', '/api/bot/report', { token, body: { requesterId: 'other', kind: 'status', ok: true, data: '{}' } })).body.success, false);
        assert.ok(getPendingInteraction('other'));
        const status = JSON.stringify({ nickname: 'Bot', automation: 'operation=idle', backend: 'backend=online' });
        assert.equal((await call('POST', '/api/bot/report', { token, body: { requesterId: 'ask', kind: 'status', ok: true, data: status } })).body.success, true);
        assert.match(JSON.stringify(replies[0].embeds[0]), /operation=idle/);
        assert.match(buildRemoteReport({ lang: 'tr' }, 'settings', false, 'invalid settings').content, /uygulamadı/);
        assert.equal(buildRemoteReport({ lang: 'en' }, 'logs', true, '["a","b"]').files.length, 1);
        assert.match(buildRemoteReport({ lang: 'en' }, 'logs', true, '{bad').content, /unreadable/);

        // MySQL outage: an answer instead of a dead process; malformed JSON is the caller's fault.
        offline = true;
        for (const [method, path] of routes) {
            const response = path === '/api/handshake' ? await handshake(HWID_B, KEY_B) : await call(method, path, { token, ...(method === 'POST' ? { body: { guildId: '2', players: [], groups: [] } } : {}) });
            assert.ok(response.status < 500 || response.status === 503 || response.status === 500, path);
        }
        assert.equal((await handshake(HWID_B, KEY_B)).status, 503);
        offline = false;
        assert.equal((await call('POST', '/api/handshake', { raw: '{bad' })).status, 400);

        // Repeated handshakes are limited per address.
        let limited = 0;
        for (let i = 0; i < 40; i++) if ((await handshake(HWID_B, KEY_B)).status === 429) limited++;
        assert.ok(limited > 0);
    } finally {
        server.closeAllConnections();
        server.close();
        Object.assign(console, quiet);
    }

    // Token lifetime, license revocation and key rotation with a controlled clock.
    let time = 1000;
    const license = { isApproved: true, deviceKeyId: null };
    const auth = createClientAuth({
        secret: crypto.randomBytes(32), now: () => time, findLicense: async () => ({ ...license }),
        bindKey: async (_, keyId) => { if (license.deviceKeyId) return false; license.deviceKeyId = keyId; return true; }
    });
    const check = async token => {
        const result = { status: 200 };
        await auth.requireClient({ get: () => 'Bearer ' + token, body: {}, query: {} },
            { status(code) { result.status = code; return this; }, json() {} }, () => {});
        return result.status;
    };
    const both = await Promise.all([auth.handshake(HWID_A, KEY_A), auth.handshake(HWID_A, KEY_B)]);
    assert.deepEqual(both.map(item => item.state).sort(), ['approved', 'new-key'], 'two first keys at once: only one is bound');
    const { token } = both.find(item => item.state === 'approved');
    assert.equal(await check(token), 200);
    license.isApproved = false;
    assert.equal(await check(token), 200, 'a positive check is cached for a minute');
    time += 60001;
    assert.equal(await check(token), 403);
    license.isApproved = true;
    assert.equal(await check(token), 200);
    license.deviceKeyId = deviceKeyId('c'.repeat(64));
    auth.forget(HWID_A);
    assert.equal(await check(token), 401, 'approving another key ends the old sessions');
    license.deviceKeyId = auth.read(token).keyId;
    auth.forget(HWID_A);
    time += TOKEN_TTL_MS;
    assert.equal(await check(token), 401);

    // Group commands: managers only by default, a chosen role, or explicitly everyone.
    const member = (permissions, roles = []) => ({ guildId: 'g', user: { id: 'u' }, guild: { ownerId: 'owner' },
        member: { permissions: { has: name => permissions.includes(name) }, roles: { cache: new Map(roles.map(id => [id, {}])) } } });
    assert.equal(hasGroupPermission(member([]), null), false);
    assert.equal(hasGroupPermission(member([]), { allowedRoleId: null }), false);
    assert.equal(hasGroupPermission(member(['ManageGuild']), { allowedRoleId: null }), true);
    assert.equal(hasGroupPermission(member([], ['r']), { allowedRoleId: 'r' }), true);
    assert.equal(hasGroupPermission(member([], ['x']), { allowedRoleId: 'r' }), false);
    assert.equal(hasGroupPermission(member([]), { allowedRoleId: 'g' }), true);
    assert.equal(hasGroupPermission({ ...member([]), user: { id: 'owner' } }, null), true);
    assert.ok(!maskHwid(HWID_A).includes(HWID_A.slice(12, 40)));
    console.log('HTTP security: OK — sessions on every route, device keys, own device only, MySQL outage, rate limit, permissions.');
    process.exit(0); // discord.js keeps timers alive
})().catch(error => { console.log = console.info; console.error(error); process.exit(1); });

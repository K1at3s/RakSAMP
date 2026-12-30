// Web panel for server managers. Off unless PANEL_URL is set.
// /panel on Discord gives a one-time link; opening it exchanges the token for a session cookie. Every
// session belongs to one Discord server and ends when its owner stops being a manager there.
const crypto = require('crypto');
const express = require('express');
const fs = require('fs');
const path = require('path');
const { createRateLimit, maskHwid } = require('./clientAuth');
const { isOnline, lastPoll } = require('./clientPresence');
const { getLinkedHwid } = require('./permissions');
const { auditPanel } = require('./commandAudit');
const { readRoster, DAY } = require('./memberActivity');
const { readRivals } = require('./rivals');
const { playerTotals, warSummary } = require('./warHistory');
const { zoneChanges } = require('./zoneHistory');

const LOGIN_MS = 5 * 60 * 1000, SESSION_MS = 8 * 60 * 60 * 1000, RECHECK_MS = 60 * 1000;
const FILES = { '/': ['index.html', 'text/html'], '/app.js': ['app.js', 'text/javascript'], '/style.css': ['style.css', 'text/css'] };
const SWITCHES = ['warAlertEnabled', 'weeklyReportEnabled', 'groupChatEnabled'];

const digest = text => crypto.createHash('sha256').update(String(text)).digest('hex');
const botId = hwid => digest(`panel-bot:${hwid}`).slice(0, 12); // the page never sees a whole HWID

// The session cookie must not travel in plain text, so http is only accepted for this computer.
function parsePanelUrl(value) {
    if (!value) return null;
    let url;
    try { url = new URL(value); } catch { throw new Error('Invalid PANEL_URL: use https://address:port'); }
    const local = ['localhost', '127.0.0.1'].includes(url.hostname);
    if (!(url.protocol === 'https:' || (url.protocol === 'http:' && local)) || url.pathname !== '/' || url.search || url.hash || url.username || url.password)
        throw new Error('Invalid PANEL_URL: use https://address:port (http only for localhost)');
    return { origin: url.origin, host: url.host, secure: url.protocol === 'https:' };
}

async function readData(db, guild, days) {
    const linked = guild.linkedHwids || [];
    const [names, wars, players, rivals, members, owners, changes, audit] = await Promise.all([
        linked.length ? db.execute(`SELECT name, hwid FROM bots WHERE hwid IN (${linked.map(() => '?').join(',')}) ORDER BY updated_at`, linked) : [],
        warSummary(db, guild.guildId, days),
        playerTotals(db, guild.guildId, days, { limit: 100 }),
        readRivals(db, guild.guildId, days),
        readRoster(db, guild.guildId),
        db.query('SELECT zone, group_name, since, seen_at FROM zone_owners ORDER BY zone'),
        zoneChanges(db, { days, limit: 100 }),
        db.execute('SELECT user_name, command, detail, status, created_at FROM command_audit WHERE guild_id=? ORDER BY created_at DESC, id DESC LIMIT 100', [guild.guildId])
    ]);
    const nameOf = new Map(names.map(row => [row.hwid, row.name]));
    const receiver = getLinkedHwid(guild);
    return {
        group: guild.groupName || '', lang: guild.lang === 'tr' ? 'tr' : 'en', days, now: Date.now(), inactiveAfter: 7 * DAY,
        bots: linked.map(hwid => ({ id: botId(hwid), name: nameOf.get(hwid) || maskHwid(hwid), online: isOnline(hwid), seen: lastPoll.get(hwid) || null, receives: hwid === receiver })),
        settings: { ...Object.fromEntries(SWITCHES.map(key => [key, guild[key] !== false])), lang: guild.lang === 'tr' ? 'tr' : 'en', bot: linked.includes(guild.activeHwid) ? botId(guild.activeHwid) : '' },
        wars, players, rivals, members, owners, changes: changes.rows, audit
    };
}

// Returns the fields to store, or null when the request is not allowed.
function readChange(body, guild) {
    const { key, value } = body || {};
    if (SWITCHES.includes(key) && typeof value === 'boolean') return { [key]: value };
    if (key === 'lang' && ['tr', 'en'].includes(value)) return { lang: value };
    if (key === 'bot' && value === '') return { activeHwid: null };
    const hwid = key === 'bot' && (guild.linkedHwids || []).find(item => botId(item) === value);
    return hwid ? { activeHwid: hwid } : null;
}

// canManage(guildId, userId): asks Discord; throws when Discord cannot be reached.
function createPanel({ site, db, Guild, canManage, now = () => Date.now() }) {
    const logins = new Map(), sessions = new Map(); // digest of the secret -> { guildId, userId, userName, expires }
    const cookieName = site.secure ? '__Host-raksamp-panel' : 'raksamp-panel';
    const cookie = { httpOnly: true, sameSite: 'strict', secure: site.secure, path: '/' };
    const files = Object.fromEntries(Object.entries(FILES).map(([url, [name, type]]) => [url, { type, content: fs.readFileSync(path.join(__dirname, '..', 'panel', name)) }]));
    const purge = map => { for (const [key, entry] of map) if (now() >= entry.expires) map.delete(key); };

    function createLoginLink(guildId, user) {
        purge(logins);
        for (const [key, entry] of logins) if (entry.userId === user.id && entry.guildId === guildId) logins.delete(key); // only the newest link works
        const token = crypto.randomBytes(32).toString('base64url');
        logins.set(digest(token), { guildId, userId: user.id, userName: String(user.username || '').slice(0, 64), expires: now() + LOGIN_MS });
        return `${site.origin}/panel/#login=${token}`; // after "#": never sent to a server, a proxy or a link preview
    }

    async function login(req, res) {
        purge(logins);
        purge(sessions);
        const key = digest(typeof req.body?.token === 'string' ? req.body.token : ''), entry = logins.get(key);
        logins.delete(key);
        if (!entry || !(await canManage(entry.guildId, entry.userId))) return res.status(401).json({ success: false, errorCode: 'LOGIN_INVALID' });
        const secret = crypto.randomBytes(32).toString('base64url');
        sessions.set(digest(secret), { ...entry, expires: now() + SESSION_MS, checked: now() });
        res.cookie(cookieName, secret, { ...cookie, maxAge: SESSION_MS });
        await auditPanel(entry, 'login');
        return res.json({ success: true });
    }

    async function requireSession(req, res, next) {
        const secret = (req.get('cookie') || '').split(/;\s*/).find(part => part.startsWith(`${cookieName}=`))?.slice(cookieName.length + 1);
        const key = digest(secret || ''), session = sessions.get(key);
        let valid = !!secret && !!session && now() < session.expires;
        if (valid && now() - session.checked >= RECHECK_MS) {
            valid = await canManage(session.guildId, session.userId);
            session.checked = now();
        }
        const guild = valid ? await Guild.findOne({ guildId: session.guildId }) : null;
        if (!guild) {
            sessions.delete(key);
            return res.status(401).json({ success: false, errorCode: 'SESSION_INVALID' });
        }
        Object.assign(req, { panel: session, panelKey: key, panelGuild: guild });
        next();
    }

    const router = express.Router();
    const route = handler => (req, res, next) => Promise.resolve().then(() => handler(req, res, next)).catch(next);
    router.use(createRateLimit({ limit: 240, windowMs: 60000 }));
    router.use((req, res, next) => {
        res.set({
            'Content-Security-Policy': "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
            'X-Content-Type-Options': 'nosniff', 'X-Frame-Options': 'DENY', 'Referrer-Policy': 'no-referrer', 'Cache-Control': 'no-store', 'Cross-Origin-Resource-Policy': 'same-origin'
        });
        // Another name pointing at this address (DNS rebinding) or a form on another site must not reach the panel.
        if (req.get('host') !== site.host) return res.status(421).json({ success: false, errorCode: 'WRONG_HOST' });
        if (req.method === 'GET') return next();
        if (req.method !== 'POST' || req.get('origin') !== site.origin || !req.is('application/json')) return res.status(403).json({ success: false, errorCode: 'WRONG_ORIGIN' });
        next();
    });
    for (const [url, file] of Object.entries(files)) router.get(url, (req, res) => url === '/' && !req.originalUrl.split('?')[0].endsWith('/')
        ? res.redirect(301, '/panel/') : res.type(file.type).send(file.content));
    router.post('/login', createRateLimit({ limit: 10, windowMs: 60000 }), route(login));
    router.use(route(requireSession));
    router.post('/logout', (req, res) => { sessions.delete(req.panelKey); res.clearCookie(cookieName, cookie); res.json({ success: true }); });
    router.get('/data', route(async (req, res) => {
        const days = [7, 30, 90, 365].includes(Number(req.query.days)) ? Number(req.query.days) : 30;
        res.json({ success: true, user: req.panel.userName, ...await readData(db, req.panelGuild, days) });
    }));
    router.post('/settings', route(async (req, res) => {
        const change = readChange(req.body, req.panelGuild);
        if (!change) return res.status(400).json({ success: false, errorCode: 'BAD_REQUEST' });
        await Guild.findOneAndUpdate({ guildId: req.panel.guildId }, { $set: change });
        await auditPanel(req.panel, `${req.body.key}: ${req.body.key === 'bot' ? maskHwid(change.activeHwid) || 'auto' : req.body.value}`);
        res.json({ success: true });
    }));
    router.use((req, res) => res.status(404).json({ success: false, errorCode: 'NOT_FOUND' }));
    return { router, createLoginLink };
}

let active = null; // set by server.js, used by /panel
module.exports = { parsePanelUrl, createPanel, setPanel: panel => { active = panel; }, getPanel: () => active, LOGIN_MS };

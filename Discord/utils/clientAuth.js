// Client identity. An HWID is only a name: it is shown on Discord and travels in plain text.
// What proves the device is its key, a random secret the client creates on first start.
// /api/handshake checks the key once and returns a signed session token; every other
// /api route accepts only that token ("Authorization: Bearer ...").
const crypto = require('node:crypto');

const HWID_PATTERN = /^BURHAN2-[A-F0-9]{32}-[A-F0-9]{16}$/;
const DEVICE_KEY_PATTERN = /^[a-f0-9]{64}$/;
const TOKEN_TTL_MS = 24 * 60 * 60 * 1000;
const LICENSE_CACHE_MS = 60 * 1000;

// Safe to store and to show to the owner; the key itself is never kept.
function deviceKeyId(deviceKey) {
    return crypto.createHash('sha256').update('raksamp-device:' + deviceKey).digest('hex').slice(0, 32);
}

// findLicense(hwid) -> { isApproved, deviceKeyId } | null
// bindKey(hwid, keyId) -> true when the license had no key yet and now has this one
function createClientAuth({ secret, findLicense, bindKey, now = Date.now }) {
    const signingKey = crypto.createHmac('sha256', secret).update('raksamp-client-session').digest();
    const licenses = new Map(); // hwid -> { keyId, at }: approved licenses, re-read every minute
    const sign = payload => crypto.createHmac('sha256', signingKey).update(payload).digest('base64url');

    function issue(hwid, keyId) {
        const payload = Buffer.from(JSON.stringify({ hwid, keyId, at: now() })).toString('base64url');
        return `${payload}.${sign(payload)}`;
    }

    function read(token) {
        const [payload, signature, extra] = String(token || '').split('.');
        if (!payload || !signature || extra !== undefined) return null;
        const expected = Buffer.from(sign(payload));
        const actual = Buffer.from(signature);
        if (expected.length !== actual.length || !crypto.timingSafeEqual(expected, actual)) return null;
        const session = JSON.parse(Buffer.from(payload, 'base64url').toString('utf8'));
        const age = now() - session.at;
        return age >= 0 && age < TOKEN_TTL_MS ? session : null;
    }

    // -> { state: 'approved', token } | { state: 'unlicensed' | 'new-key', keyId }
    async function handshake(hwid, deviceKey) {
        const keyId = deviceKeyId(deviceKey);
        let license = await findLicense(hwid);
        if (!license?.isApproved) return { state: 'unlicensed', keyId };
        // Licenses approved before device keys existed are bound to the first key that shows up.
        if (!license.deviceKeyId && !(await bindKey(hwid, keyId))) license = await findLicense(hwid);
        else if (!license.deviceKeyId) license = { ...license, deviceKeyId: keyId };
        if (license?.deviceKeyId !== keyId) return { state: 'new-key', keyId };
        licenses.set(hwid, { keyId, at: now() });
        return { state: 'approved', keyId, token: issue(hwid, keyId) };
    }

    async function requireClient(req, res, next) {
        const session = read(/^Bearer (\S+)$/.exec(req.get('authorization') || '')?.[1]);
        if (!session) return res.status(401).json({ success: false, errorCode: 'SESSION_INVALID' });
        const { hwid, keyId } = session;
        let known = licenses.get(hwid);
        if (!known || now() - known.at >= LICENSE_CACHE_MS) {
            const license = await findLicense(hwid);
            if (!license?.isApproved) {
                licenses.delete(hwid);
                return res.status(403).json({ success: false, errorCode: 'LICENSE_REVOKED' });
            }
            known = { keyId: license.deviceKeyId, at: now() };
            licenses.set(hwid, known);
        }
        if (known.keyId !== keyId) return res.status(401).json({ success: false, errorCode: 'SESSION_INVALID' });
        // Routes read the device from the body or the query; it can only be the authenticated one.
        for (const source of [req.body, req.query]) {
            if (!source || typeof source !== 'object') continue;
            if (source.hwid !== undefined && source.hwid !== hwid) return res.status(403).json({ success: false, errorCode: 'HWID_MISMATCH' });
            source.hwid = hwid;
        }
        req.hwid = hwid;
        next();
    }

    return { handshake, requireClient, read, forget: hwid => licenses.delete(hwid) };
}

function createRateLimit({ limit, windowMs, now = Date.now }) {
    const hits = new Map();
    return function rateLimit(req, res, next) {
        const time = now();
        if (hits.size > 1000) for (const [key, entry] of hits) if (time >= entry.reset) hits.delete(key);
        const key = req.ip || 'unknown';
        let entry = hits.get(key);
        if (!entry || time >= entry.reset) hits.set(key, entry = { count: 0, reset: time + windowMs });
        if (++entry.count > limit) return res.status(429).json({ success: false, errorCode: 'RATE_LIMITED' });
        next();
    };
}

// For log lines and shared channels.
function maskHwid(hwid) {
    const text = String(hwid || '');
    return text.length > 16 ? `${text.slice(0, 12)}…${text.slice(-4)}` : text;
}

module.exports = { createClientAuth, createRateLimit, deviceKeyId, maskHwid, HWID_PATTERN, DEVICE_KEY_PATTERN, TOKEN_TTL_MS };

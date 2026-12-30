process.env.DISCORD_BOT_TOKEN ||= 'selftest-placeholder';
process.env.RAKSAMP_AES_SECRET ||= 'selftest-only-secret-material-at-least-32-characters';
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const https = require('node:https');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { makeCertificate, writeCertificate } = require('./make-certificate');
const { loadTls, createListener } = require('./utils/tls');
const { app } = require('./server');

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'raksamp-tls-'));
const file = (name, content) => { const target = path.join(directory, name); fs.writeFileSync(target, content); return target; };

const get = (module, options) => new Promise(resolve => {
    const request = module.get({ host: '127.0.0.1', path: '/api/bot/status', agent: false, timeout: 5000, ...options }, response => {
        response.resume().on('end', () => resolve(response.statusCode));
    });
    request.on('timeout', () => request.destroy(new Error('timeout'))).on('error', err => resolve(err.code || err.message));
});

(async () => {
    const tls = path.join(directory, 'tls');
    const fingerprint = writeCertificate(tls, ['192.0.2.7', 'bot.example.test']);
    const certFile = path.join(tls, 'backend.crt'), keyFile = path.join(tls, 'backend.key');
    const before = fs.readFileSync(keyFile, 'utf8');
    assert.throws(() => writeCertificate(tls, []), /zaten var/);
    assert.equal(fs.readFileSync(keyFile, 'utf8'), before);
    assert.throws(() => makeCertificate(['bad host']), /Gecersiz adres/);

    const loaded = loadTls({ certFile, keyFile });
    assert.equal(loaded.fingerprint, fingerprint);
    assert.match(fingerprint, /^[a-f0-9]{64}$/);
    const parsed = new crypto.X509Certificate(loaded.cert);
    assert.ok(parsed.verify(parsed.publicKey) && parsed.checkIP('192.0.2.7') && parsed.checkHost('bot.example.test') && !parsed.checkHost('other.test'));

    assert.equal(loadTls({ certFile: '', keyFile: '' }), null);
    assert.throws(() => loadTls({ certFile, keyFile: '' }), /birlikte/);
    assert.throws(() => loadTls({ certFile, keyFile: path.join(tls, 'missing') }), /ENOENT/);
    assert.throws(() => loadTls({ certFile, keyFile: file('other.key', makeCertificate().key) }), /anahtari degil/);
    const old = makeCertificate([], 1, new Date(Date.now() - 3 * 365 * 86400000));
    assert.throws(() => loadTls({ certFile: file('old.crt', old.cert), keyFile: file('old.key', old.key) }), /suresi dolmus/);

    const server = createListener(app, loaded);
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const { port } = server.address();
    assert.equal(await get(https, { port, ca: loaded.cert }), 401); // the real API, still asking for a session
    assert.notEqual(await get(https, { port }), 401); // nobody trusts it by accident
    assert.notEqual(await get(http, { port }), 401); // no plain HTTP on the same port
    server.closeAllConnections?.();
    server.close();

    // Half a configuration must stop the backend instead of serving plain HTTP.
    const broken = spawnSync(process.execPath, [path.join(__dirname, 'server.js')], {
        env: { ...process.env, PORT: '0', TLS_CERT_FILE: certFile, TLS_KEY_FILE: path.join(tls, 'missing') }, timeout: 20000, windowsHide: true, encoding: 'utf8'
    });
    assert.equal(broken.status, 1);
    assert.match(broken.stderr, /HTTPS baslatilamadi/);

    fs.rmSync(directory, { recursive: true });
    console.log('TLS: OK — certificate maker, fingerprint, wrong or expired pairs, HTTPS only, no fallback.');
    process.exit(0);
})().catch(err => { console.error(err); process.exit(1); });

const crypto = require('crypto');
const fs = require('fs');
const http = require('http');
const https = require('https');
const path = require('path');

const root = path.join(__dirname, '..');

// Returns null for plain HTTP. Throws when only a part of the settings is usable.
function loadTls({ certFile, keyFile }) {
    if (!certFile && !keyFile) return null;
    if (!certFile || !keyFile) throw new Error('TLS_CERT_FILE ve TLS_KEY_FILE birlikte ayarlanmali.');
    const cert = fs.readFileSync(path.resolve(root, certFile)), key = fs.readFileSync(path.resolve(root, keyFile));
    const parsed = new crypto.X509Certificate(cert); // the first one in the file is the server's own
    if (!parsed.checkPrivateKey(crypto.createPrivateKey(key))) throw new Error('TLS_KEY_FILE bu sertifikanin anahtari degil.');
    if (new Date(parsed.validTo) < new Date()) throw new Error(`Sertifikanin suresi dolmus (${parsed.validTo}).`);
    return { cert, key, validTo: parsed.validTo, fingerprint: parsed.fingerprint256.replace(/:/g, '').toLowerCase() };
}

function createListener(app, tls) {
    return tls ? https.createServer({ cert: tls.cert, key: tls.key, minVersion: 'TLSv1.2' }, app) : http.createServer(app);
}

module.exports = { loadTls, createListener };

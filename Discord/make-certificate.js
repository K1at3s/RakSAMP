// Makes a self-signed certificate for the API: node make-certificate.js [address ...]
// The client accepts it by its SHA-256 (backend_certificate in RakSAMPClient.xml), so no certificate authority is needed.
const crypto = require('crypto');
const fs = require('fs');
const net = require('net');
const path = require('path');

// DER, only what a certificate needs.
function der(tag, ...parts) {
    const body = Buffer.concat(parts);
    const size = body.length < 128 ? [body.length] : body.length < 256 ? [0x81, body.length] : [0x82, body.length >> 8, body.length & 255];
    return Buffer.concat([Buffer.from([tag, ...size]), body]);
}
const sequence = (...parts) => der(0x30, ...parts);
const oid = hex => der(0x06, Buffer.from(hex, 'hex'));
const bits = content => der(0x03, Buffer.from([0]), content);
const time = date => der(0x18, Buffer.from(date.toISOString().replace(/[-:T]|\.\d+/g, '')));

function addressName(address) {
    if (net.isIPv4(address)) return der(0x87, Buffer.from(address.split('.').map(Number)));
    if (!/^[A-Za-z0-9.-]{1,253}$/.test(address)) throw new Error(`Gecersiz adres: ${address}`);
    return der(0x82, Buffer.from(address));
}

function makeCertificate(addresses = [], years = 10, now = new Date()) {
    const { publicKey, privateKey } = crypto.generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
    const names = [...new Set([...addresses, 'localhost', '127.0.0.1'])].map(addressName);
    const serial = crypto.randomBytes(16);
    serial[0] = (serial[0] & 0x7f) | 0x40; // positive, no leading zero
    const signature = sequence(oid('2a8648ce3d040302')); // ecdsa-with-SHA256
    const subject = sequence(der(0x31, sequence(oid('550403'), der(0x0c, Buffer.from('Backend API')))));
    const from = new Date(Math.floor(now.getTime() / 1000) * 1000 - 86400000);
    const until = new Date(from);
    until.setUTCFullYear(until.getUTCFullYear() + years);
    const body = sequence(
        der(0xa0, der(0x02, Buffer.from([2]))), // version 3
        der(0x02, serial),
        signature,
        subject,
        sequence(time(from), time(until)),
        subject,
        publicKey.export({ type: 'spki', format: 'der' }),
        der(0xa3, sequence(sequence(oid('551d11'), der(0x04, sequence(...names))))) // subjectAltName
    );
    const raw = sequence(body, signature, bits(crypto.sign('sha256', body, privateKey)));
    return {
        cert: `-----BEGIN CERTIFICATE-----\n${raw.toString('base64').match(/.{1,64}/g).join('\n')}\n-----END CERTIFICATE-----\n`,
        key: privateKey.export({ type: 'pkcs8', format: 'pem' }),
        fingerprint: crypto.createHash('sha256').update(raw).digest('hex')
    };
}

// Never replaces an existing pair: the clients would stop trusting the backend.
function writeCertificate(directory, addresses) {
    const certFile = path.join(directory, 'backend.crt'), keyFile = path.join(directory, 'backend.key');
    for (const file of [certFile, keyFile]) if (fs.existsSync(file)) throw new Error(`${file} zaten var. Yenisini istiyorsan once eskisini baska yere tasi.`);
    const made = makeCertificate(addresses);
    fs.mkdirSync(directory, { recursive: true });
    fs.writeFileSync(keyFile, made.key, { flag: 'wx', mode: 0o600 });
    fs.writeFileSync(certFile, made.cert, { flag: 'wx' });
    return made.fingerprint;
}

if (require.main === module) {
    try {
        const fingerprint = writeCertificate(path.join(__dirname, 'tls'), process.argv.slice(2));
        console.log(`Hazir. Discord/.env icine ekle:\n  TLS_CERT_FILE=tls/backend.crt\n  TLS_KEY_FILE=tls/backend.key\n\nclient/bin/RakSAMPClient.xml icindeki <automation> satirina yaz:\n  backend_url="https://ADRES:3001"\n  backend_certificate="${fingerprint}"\n\ntls/backend.key gizlidir; kimseyle paylasma.`);
    } catch (err) { console.error(err.message); process.exit(1); }
}
module.exports = { makeCertificate, writeCertificate };

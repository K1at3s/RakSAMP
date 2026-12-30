// Runs the client's HTTPS check against real TLS servers on this computer. No window, at most two minutes.
const assert = require('assert/strict');
const { spawn } = require('child_process');
const path = require('path');
const { makeCertificate } = require('../../Discord/make-certificate');
const { createListener } = require('../../Discord/utils/tls');

const received = [];
function answer(req, res) {
    const url = req.url;
    let size = 0;
    const chunks = [];
    received.push(url); // counted when the headers arrive, before any body
    req.on('data', chunk => { size += chunk.length; chunks.push(chunk); });
    req.on('end', () => {
        if (url === '/api/handshake') {
            assert.match(JSON.parse(Buffer.concat(chunks)).deviceKey, /^[a-f0-9]{64}$/);
            return res.end(JSON.stringify({ success: true, sessionToken: 'https-token', config: { commandPrefix: '?' } }));
        }
        if (url === '/echo?name=%20a') {
            assert.equal(req.headers.authorization, 'Bearer secret-token');
            assert.equal(req.headers['content-type'], 'application/json');
            assert.equal(Number(req.headers['content-length']), size);
            return res.end(Buffer.concat(chunks));
        }
        if (url === '/status') { res.statusCode = 418; return res.end('teapot'); }
        if (url === '/redirect') { res.writeHead(302, { location: '/status' }); return res.end(); }
        if (url.startsWith('/cut')) { res.writeHead(200, url === '/cut' ? { 'content-length': 1000 } : {}); res.write('part'); return setTimeout(() => res.destroy(), 50); }
        if (url === '/slow') return setTimeout(() => res.end('late'), 5000).unref();
        res.statusCode = 404; res.end();
    });
}

async function main() {
    const own = makeCertificate(), other = makeCertificate();
    const servers = [own, other].map(made => createListener(answer, made));
    for (const server of servers) await new Promise((resolve, reject) => server.on('error', reject).listen(0, '127.0.0.1', resolve));
    const [port, otherPort] = servers.map(server => server.address().port);
    const code = await new Promise((resolve, reject) => {
        const child = spawn(path.join(__dirname, 'obj/runtime-replay/RuntimeReplayTests.exe'), ['--https', port, otherPort, own.fingerprint],
            { cwd: path.join(__dirname, '../..'), stdio: 'inherit', windowsHide: true, timeout: 120000 });
        child.on('error', reject).on('exit', resolve);
    });
    assert.equal(code, 0);
    assert.equal(received.filter(url => url === '/refused').length, 0, 'a request reached a server whose certificate was refused');
    assert.equal(received.filter(url => url.startsWith('/echo')).length, 20);
}
main().then(() => process.exit(0), err => { console.error(err); process.exit(1); });

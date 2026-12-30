const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { supervise } = require('./supervise');

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'raksamp-supervise-'));
const codes = path.join(dir, 'codes.json');
const script = path.join(dir, 'backend.js');
// Ends with the next code from the list; without one it ends with 0, which ends the watch.
fs.writeFileSync(script, `
const fs = require('fs');
const left = JSON.parse(fs.readFileSync(${JSON.stringify(codes)}, 'utf8'));
const code = left.shift() ?? 0;
fs.writeFileSync(${JSON.stringify(codes)}, JSON.stringify(left));
if (code === 'wait') setTimeout(() => process.exit(5), 15000); else process.exit(code);
`);
// Whatever happens, this test never keeps starting processes.
const guard = setTimeout(() => { console.error('supervise test took too long'); process.exit(1); }, 30000);

async function run(list, options = {}, during = () => {}) {
    fs.writeFileSync(codes, JSON.stringify(list));
    const lines = [];
    const backend = supervise({ args: [script], minDelay: 20, maxDelay: 40, maxQuickCrashes: 4, log: text => lines.push(text), ...options });
    during(backend);
    return { code: await backend.done, lines, left: JSON.parse(fs.readFileSync(codes, 'utf8')) };
}

(async () => {
    let result = await run([1, 7, 0, 9]);
    assert.deepStrictEqual([result.code, result.left], [0, [9]], 'a clean end is final');
    assert.match(result.lines[0], /exit code 1.*restart in 0\.02 s/);
    assert.match(result.lines[1], /exit code 7.*restart in 0\.04 s/);

    result = await run([1, 1, 1, 1, 1, 1]);
    assert.deepStrictEqual([result.code, result.left.length], [1, 2], 'a crash loop is given up');
    assert.match(result.lines.at(-1), /Gave up after 4/);

    result = await run([1, 1, 1, 1, 1, 0], { quick: 0 });
    assert.deepStrictEqual([result.code, result.left.length], [0, 0], 'failures after a longer run do not count');

    const before = Date.now();
    result = await run(['wait'], {}, backend => setTimeout(backend.stop, 1500));
    assert.strictEqual(result.code, 0, 'stop ends the backend');
    assert.ok(Date.now() - before < 10000, 'stop does not wait for the backend');

    result = await run([1, 1], { minDelay: 10000 }, backend => setTimeout(backend.stop, 1500));
    assert.deepStrictEqual([result.code, result.left.length], [0, 1], 'stop works during the wait');

    result = await run([], { command: path.join(dir, 'missing.exe'), maxQuickCrashes: 2 });
    assert.strictEqual(result.code, 1, 'a program that cannot start is given up');

    clearTimeout(guard);
    fs.rmSync(dir, { recursive: true, force: true });
    console.log('Supervise self-test: OK');
})().catch(error => { console.error(error); process.exit(1); });

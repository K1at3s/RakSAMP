// Keeps the backend running: `node supervise.js` (or `bun supervise.js`) instead of `node server.js`.
// A crash starts it again after a wait that doubles each time; Ctrl+C ends both.
const { spawn } = require('child_process');
const path = require('path');

function supervise({
    command = process.execPath,
    args = [path.join(__dirname, 'server.js')],
    minDelay = 5000,
    maxDelay = 300000,
    healthy = 600000, // a run at least this long resets the wait
    quick = 60000, // a run shorter than this counts towards giving up
    maxQuickCrashes = 10,
    log = text => console.log(`[${new Date().toISOString()}] ${text}`)
} = {}) {
    let child = null, timer = null, stopping = false, finish;
    const done = new Promise(resolve => { finish = resolve; });
    let delay = minDelay, quickCrashes = 0;

    function run() {
        timer = null;
        const started = Date.now();
        let ended = false;
        child = spawn(command, args, { stdio: 'inherit', windowsHide: true });
        const onEnd = (code, reason) => {
            if (ended) return; // a failed start reports both error and exit
            ended = true;
            child = null;
            if (stopping || code === 0) return finish(0);
            const ran = Date.now() - started;
            quickCrashes = ran < quick ? quickCrashes + 1 : 0;
            if (quickCrashes >= maxQuickCrashes) {
                log(`Gave up after ${quickCrashes} quick failures in a row (${reason}). Check the messages above.`);
                return finish(1);
            }
            if (ran >= healthy) delay = minDelay;
            log(`Backend ended (${reason}) after ${Math.round(ran / 1000)} s; restart in ${delay / 1000} s.`);
            timer = setTimeout(run, delay);
            delay = Math.min(maxDelay, delay * 2);
        };
        child.on('error', err => onEnd(1, err.message));
        child.on('exit', (code, signal) => onEnd(code, signal ? `signal ${signal}` : `exit code ${code}`));
    }
    function stop() {
        stopping = true;
        if (timer) { clearTimeout(timer); finish(0); }
        if (child) child.kill();
    }
    run();
    return { stop, done };
}

if (require.main === module) {
    const backend = supervise();
    for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, backend.stop);
    backend.done.then(code => process.exit(code));
}
module.exports = { supervise };

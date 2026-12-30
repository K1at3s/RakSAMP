// Istemci 2 dakika sessiz kalinca bir kez, geri donunce bir kez haber verir.
// Backend acildigindan beri hic gorulmeyen istemciler icin uyari yoktur.
const OFFLINE_MS = 2 * 60 * 1000;

function createPresenceMonitor({ lastSeen, notify, now = Date.now, offlineMs = OFFLINE_MS }) {
    const offline = new Map(); // hwid -> son gorulme
    return function check() {
        for (const [hwid, seen] of lastSeen) {
            const silent = now() - seen >= offlineMs;
            if (silent === offline.has(hwid)) continue;
            if (silent) offline.set(hwid, seen);
            const lost = offline.get(hwid);
            if (!silent) offline.delete(hwid);
            Promise.resolve(notify(hwid, { online: !silent, since: lost, minutes: Math.round((now() - lost) / 60000) }))
                .catch(err => console.error('Bot durum bildirimi:', err.message));
        }
    };
}

module.exports = { createPresenceMonitor, OFFLINE_MS };

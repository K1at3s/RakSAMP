const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');

const HOUR = 3600000;

// The backup files are the record of what ran: nothing else has to be stored, and a missed hour is made up
// for as soon as the backend runs again.
function newestBackup(directory, database) {
    let newest = 0;
    let names = [];
    try { names = fs.readdirSync(directory); } catch (err) { if (err.code !== 'ENOENT') throw err; }
    for (const name of names) {
        if (!name.startsWith(`${database}-`) || !/^\d{8}T\d{9}Z\.sql$/.test(name.slice(database.length + 1))) continue;
        newest = Math.max(newest, fs.statSync(path.join(directory, name)).mtimeMs);
    }
    return newest;
}

// Latest moment, not later than now, at which a backup should have been made (local time of the server).
function lastDue(hour, now) {
    const due = new Date(now);
    due.setHours(hour, 0, 0, 0);
    if (due > now) due.setDate(due.getDate() - 1);
    return due.getTime();
}

// notify(ok, error): once when backups start to fail and once when they work again.
function createDailyBackup({ hour, directory, database, run, notify, now = Date.now }) {
    let running = false, failing = false, retryAt = 0;
    return async function check() {
        if (running || now() < retryAt) return false;
        running = true;
        try {
            if (newestBackup(directory, database) >= lastDue(hour, now())) return false;
            const file = await run();
            console.log(`💾 Yedek alindi: ${file}`);
            if (failing) { failing = false; await notify(true); }
            return true;
        } catch (err) {
            retryAt = now() + HOUR;
            console.error('Yedek alinamadi (1 saat sonra yeniden denenecek):', err.message);
            if (!failing) { failing = true; await notify(false, err); }
            return false;
        } finally { running = false; }
    };
}

// Runs Backup-MySql.ps1, so the files can be restored with Restore-MySql.ps1.
function runBackup({ mysql, directory, keepDays, mysqlBin, timeout = HOUR / 2 }) {
    const args = ['-NoProfile', '-NonInteractive', ...(process.platform === 'win32' ? ['-ExecutionPolicy', 'Bypass'] : []),
        '-File', path.join(__dirname, '..', 'Backup-MySql.ps1'), '-Database', mysql.database, '-HostName', mysql.host, '-Port', String(mysql.port),
        '-User', mysql.user, '-BackupDirectory', directory, '-RetentionDays', String(keepDays), ...(mysqlBin ? ['-MySqlBin', mysqlBin] : [])];
    return new Promise((resolve, reject) => {
        const child = spawn(process.platform === 'win32' ? 'powershell.exe' : 'pwsh', args, {
            env: { ...process.env, RAKSAMP_DB_PASSWORD: mysql.password }, windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'], timeout
        });
        let output = '', errors = '';
        child.stdout.on('data', chunk => { output += chunk; });
        child.stderr.on('data', chunk => { errors = (errors + chunk).slice(-2000); });
        child.on('error', reject);
        child.on('close', code => {
            const file = /^Backup created: (.+?)\r?$/m.exec(output)?.[1];
            if (code === 0 && file) resolve(file);
            else reject(new Error(errors.replace(/\s+/g, ' ').trim().slice(0, 300) || `exit code ${code}`));
        });
    });
}

// mysqldump lies next to a MySQL server on this computer; otherwise the script looks in its usual places.
async function findMysqlBin(db) {
    const [row] = await db.query('SELECT @@basedir AS basedir').catch(() => []);
    const bin = row?.basedir ? path.join(row.basedir, 'bin') : '';
    return bin && fs.existsSync(path.join(bin, 'mysqldump.exe')) ? bin : '';
}

module.exports = { createDailyBackup, runBackup, findMysqlBin, newestBackup, lastDue };

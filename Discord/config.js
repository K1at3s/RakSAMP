const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

// Load local settings without overriding process-level environment values.
const localEnv = path.join(__dirname, '.env');
if (fs.existsSync(localEnv)) {
    for (const line of fs.readFileSync(localEnv, 'utf8').replace(/^\uFEFF/, '').split(/\r?\n/)) {
        const match = line.match(/^\s*(?:export\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*?)\s*$/);
        if (!match || process.env[match[1]] !== undefined) continue;
        let value = match[2];
        if ((value.startsWith('"') && value.endsWith('"')) || (value.startsWith("'") && value.endsWith("'"))) value = value.slice(1, -1);
        else value = value.replace(/\s+#.*$/, '').trim();
        process.env[match[1]] = value;
    }
}

function requiredSecret(name, minimumLength = 1) {
    const value = process.env[name];
    if (typeof value !== 'string' || value.length < minimumLength) {
        throw new Error(`Missing or invalid required environment variable: ${name}`);
    }
    return value;
}

function optionalInteger(name, low, high, fallback) {
    const value = process.env[name];
    if (value === undefined || value === '') return fallback;
    if (!/^\d+$/.test(value) || Number(value) < low || Number(value) > high) throw new Error(`Invalid ${name}: use a number from ${low} to ${high}`);
    return Number(value);
}

const botToken = requiredSecret('DISCORD_BOT_TOKEN');
const aesSecret = requiredSecret('RAKSAMP_AES_SECRET', 32);
module.exports = {
    PORT: Number.parseInt(process.env.PORT || '3001', 10),
    // Only this computer by default. Set HOST=0.0.0.0 when clients connect from other machines.
    HOST: process.env.HOST || '127.0.0.1',
    // Both set: the API is served over HTTPS (see make-certificate.js).
    TLS: { certFile: process.env.TLS_CERT_FILE || '', keyFile: process.env.TLS_KEY_FILE || '' },
    PANEL_URL: process.env.PANEL_URL || '',
    DISCORD_BOT_TOKEN: botToken,
    DB: 'mysql',
    MYSQL: {
        host: process.env.MYSQL_HOST || '127.0.0.1',
        port: Number.parseInt(process.env.MYSQL_PORT || '3306', 10),
        user: process.env.MYSQL_USER || 'raksamp',
        password: process.env.MYSQL_PASSWORD || '',
        database: process.env.MYSQL_DB || 'raksamp',
        waitForConnections: true,
        connectionLimit: 5
    },
    // hour null = no automatic backup
    BACKUP: {
        hour: optionalInteger('BACKUP_HOUR', 0, 23, null),
        keepDays: optionalInteger('BACKUP_KEEP_DAYS', 1, 3650, 14),
        directory: path.resolve(__dirname, process.env.BACKUP_DIR || 'backups'),
        mysqlBin: process.env.MYSQL_BIN || ''
    },
    AES_SECRET_KEY: crypto.createHash('sha256').update(aesSecret, 'utf8').digest(),
    GOOGLE_SHEETS: {
        serviceAccountFile: process.env.GS_SERVICE_ACCOUNT_FILE || '',
        spreadsheetId: process.env.GS_SPREADSHEET_ID || '',
        ownerEmail: process.env.GS_OWNER_EMAIL || ''
    }
};

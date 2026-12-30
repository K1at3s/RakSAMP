'use strict';
// Everything shown here comes from the game or from Discord, so it is only ever set as text.
const TEXT = {
    tr: {
        overview: 'Genel', wars: 'Savaşlar', players: 'Oyuncular', members: 'Üyeler', zones: 'Bölgeler', audit: 'Komut kaydı', settings: 'Ayarlar',
        logout: 'Çıkış', days: n => `Son ${n} gün`, war: 'Savaş', winRate: 'Kazanma oranı', kd: 'K/D', botsOnline: 'Açık bot', inactive: '7+ gündür girmeyen',
        hours: 'Saatlere göre savaşlar (Türkiye saati)', hourTip: (n, p) => [`${n} savaş`, n ? `%${p} kazanıldı` : ''], table: 'Tablo olarak göster', hour: 'Saat',
        rivals: 'Rakipler', group: 'Grup', won: 'Galibiyet', rate: 'Oran', last: 'Son savaş', recent: 'Son savaşlar', date: 'Tarih', enemy: 'Rakip', zone: 'Bölge', result: 'Sonuç', score: 'Skor',
        win: 'Kazanıldı', loss: 'Kaybedildi', player: 'Oyuncu', kills: 'Öldürme', assists: 'Asist', deaths: 'Ölüm', damage: 'Hasar', rank: 'Rütbe', role: 'Rol', lastActive: 'Son giriş', idle: 'Gün',
        owners: 'Bilinen sahipler', owner: 'Sahibi', since: 'Beri', seen: 'Son görülme', changes: 'El değiştirenler', from: 'Kimden', to: 'Kime', source: 'Kaynak', bySource: { war: 'savaş', scan: 'tarama' },
        who: 'Kişi', command: 'Komut', detail: 'Ayrıntı', status: 'Sonuç', filter: 'Ara…', none: 'Kayıt yok.', shown: (a, b) => `${b} kaydın ilk ${a} tanesi`,
        bots: 'Botlar', bot: 'Bot', state: 'Durum', online: 'açık', offline: 'kapalı', receives: 'komutları alır', auto: 'Otomatik (açık olan ilk bot)',
        warAlertEnabled: ['Savaş uyarısı', 'Savaş başlayınca ve bir bölge el değiştirince kanala mesaj'], weeklyReportEnabled: ['Haftalık rapor', 'Pazartesi 10:00'],
        groupChatEnabled: ['Grup sohbeti köprüsü', 'Oyundaki grup sohbeti ↔ Discord kanalı'], language: ['Bot dili', 'Oyun içi ve Discord mesajları'], receiver: ['Komutları alan bot', 'Birden fazla bot bağlıysa'],
        saved: 'Kaydedildi.', failed: 'Kaydedilemedi. Sayfayı yenileyip tekrar dene.', loading: 'Yükleniyor…',
        needLogin: "Oturum yok veya süresi doldu. Discord'da /panel yazıp yeni bağlantıyı aç.", badLogin: "Bu bağlantı kullanılmış veya süresi dolmuş. Discord'da /panel yazıp yenisini al.", offlineError: 'Backend yanıt vermiyor. Biraz sonra sayfayı yenile.'
    },
    en: {
        overview: 'Overview', wars: 'Wars', players: 'Players', members: 'Members', zones: 'Zones', audit: 'Command log', settings: 'Settings',
        logout: 'Log out', days: n => `Last ${n} days`, war: 'Wars', winRate: 'Win rate', kd: 'K/D', botsOnline: 'Bots online', inactive: 'Inactive for 7+ days',
        hours: 'Wars by hour (Turkish time)', hourTip: (n, p) => [`${n} wars`, n ? `${p}% won` : ''], table: 'Show as a table', hour: 'Hour',
        rivals: 'Rivals', group: 'Group', won: 'Won', rate: 'Rate', last: 'Last war', recent: 'Recent wars', date: 'Date', enemy: 'Enemy', zone: 'Zone', result: 'Result', score: 'Score',
        win: 'Won', loss: 'Lost', player: 'Player', kills: 'Kills', assists: 'Assists', deaths: 'Deaths', damage: 'Damage', rank: 'Rank', role: 'Role', lastActive: 'Last active', idle: 'Days',
        owners: 'Known owners', owner: 'Owner', since: 'Since', seen: 'Last seen', changes: 'Changed hands', from: 'From', to: 'To', source: 'Source', bySource: { war: 'war', scan: 'scan' },
        who: 'Person', command: 'Command', detail: 'Detail', status: 'Result', filter: 'Search…', none: 'No records.', shown: (a, b) => `First ${a} of ${b} records`,
        bots: 'Bots', bot: 'Bot', state: 'State', online: 'online', offline: 'offline', receives: 'receives commands', auto: 'Automatic (first online bot)',
        warAlertEnabled: ['War alert', 'Message when a war starts or a zone changes hands'], weeklyReportEnabled: ['Weekly report', 'Mondays at 10:00 Turkish time'],
        groupChatEnabled: ['Group chat bridge', 'In-game group chat ↔ Discord channel'], language: ['Bot language', 'In-game and Discord messages'], receiver: ['Bot that receives commands', 'When more than one bot is linked'],
        saved: 'Saved.', failed: 'Could not be saved. Reload the page and try again.', loading: 'Loading…',
        needLogin: 'No session, or it has expired. Use /panel on Discord and open the new link.', badLogin: 'This link was used already or has expired. Get a new one with /panel on Discord.', offlineError: 'The backend does not answer. Reload the page in a moment.'
    }
};
const TABS = ['overview', 'wars', 'players', 'members', 'zones', 'audit', 'settings'];
const PAGE = 200; // rows drawn at once
const $ = id => document.getElementById(id);
let t = navigator.language.startsWith('tr') ? TEXT.tr : TEXT.en, data = null;

function el(tag, properties = {}, ...children) {
    const node = Object.assign(document.createElement(tag), properties);
    node.append(...children.filter(child => child !== null && child !== undefined));
    return node;
}
const locale = () => t === TEXT.tr ? 'tr-TR' : 'en-GB';
const when = value => value ? new Date(value).toLocaleString(locale(), { timeZone: 'Europe/Istanbul', day: '2-digit', month: '2-digit', year: '2-digit', hour: '2-digit', minute: '2-digit' }) : '—';
const count = value => Number(value || 0).toLocaleString(locale());
const kd = (kills, deaths) => (kills / Math.max(deaths, 1)).toLocaleString(locale(), { minimumFractionDigits: 2, maximumFractionDigits: 2 });
const percent = entry => entry && entry.wars ? Math.round(entry.wins * 100 / entry.wars) : 0;
const rate = entry => t === TEXT.tr ? `%${percent(entry)}` : `${percent(entry)}%`;
const section = (title, ...children) => el('section', {}, el('h2', { textContent: title }), ...children);

// columns: [title, value(row), 'number' | undefined]; a value may be a node
function table(columns, rows) {
    if (!rows.length) return el('p', { className: 'note', textContent: t.none });
    const body = rows.slice(0, PAGE).map(row => el('tr', {}, ...columns.map(([, value, kind]) => {
        const content = value(row);
        return el('td', { className: kind || '' }, content instanceof Node ? content : String(content ?? '—'));
    })));
    return el('div', { className: 'table' },
        el('table', {}, el('thead', {}, el('tr', {}, ...columns.map(([title, , kind]) => el('th', { className: kind || '', scope: 'col', textContent: title })))), el('tbody', {}, ...body)),
        rows.length > PAGE ? el('p', { className: 'note', textContent: t.shown(PAGE, rows.length) }) : null);
}

function filtered(columns, rows, textOf) {
    const input = el('input', { className: 'filter', type: 'search', placeholder: t.filter, ariaLabel: t.filter }), holder = el('div', {}, table(columns, rows));
    input.addEventListener('input', () => {
        const wanted = input.value.trim().toLocaleLowerCase(locale());
        holder.replaceChildren(table(columns, rows.filter(row => textOf(row).toLocaleLowerCase(locale()).includes(wanted))));
    });
    return el('div', {}, input, holder);
}

function hourChart(entries) {
    const hours = Array.from({ length: 24 }, (_, hour) => entries.find(entry => entry.key === hour) || { key: hour, wars: 0, wins: 0 });
    const step = Math.max(1, Math.ceil(Math.max(...hours.map(entry => entry.wars)) / 2)), top = step * 2;
    const name = hour => `${String(hour).padStart(2, '0')}:00–${String((hour + 1) % 24).padStart(2, '0')}:00`;
    const scale = el('div', { className: 'scale' }), plot = el('div', { className: 'plot' });
    for (const value of [0, step, top]) {
        const tick = el('span', { textContent: count(value) }), line = el('div', { className: 'grid' });
        tick.style.bottom = line.style.bottom = `${value * 100 / top}%`;
        scale.append(tick);
        if (value) plot.append(line);
    }
    const columns = hours.map(entry => {
        const lines = t.hourTip(entry.wars, percent(entry)), bar = el('i');
        bar.style.height = `${entry.wars * 100 / top}%`;
        return el('button', { type: 'button', className: 'hour', ariaLabel: `${name(entry.key)}: ${lines.filter(Boolean).join(', ')}` }, bar,
            el('span', { className: 'tip' }, el('b', { textContent: name(entry.key) }), ...lines.filter(Boolean).map(text => el('div', { textContent: text }))));
    });
    plot.append(...columns);
    return el('div', {},
        el('div', { className: 'chart' }, scale, plot, el('div', { className: 'hours' }, ...hours.map(entry => el('span', { textContent: entry.key % 3 ? '' : String(entry.key).padStart(2, '0') })))),
        el('details', {}, el('summary', { textContent: t.table }), table([[t.hour, row => name(row.key)], [t.war, row => count(row.wars), 'number'], [t.won, row => count(row.wins), 'number']], hours.filter(entry => entry.wars))));
}

const outcome = won => el('span', { className: won ? 'good' : 'bad', textContent: won ? `▲ ${t.win}` : `▼ ${t.loss}` });
const idleDays = row => row.last_active_at ? Math.floor((data.now - new Date(row.last_active_at)) / 86400000) : null;

const VIEWS = {
    overview() {
        const { wars, bots, members, rivals } = data, idle = members.filter(row => row.last_active_at && data.now - new Date(row.last_active_at) >= data.inactiveAfter).length;
        const tile = (label, value) => el('div', { className: 'tile' }, el('b', { textContent: value }), el('span', { textContent: label }));
        return [
            el('div', { className: 'tiles' }, tile(t.war, count(wars.wars)), tile(t.winRate, wars.wars ? rate(wars) : '—'), tile(t.kd, wars.wars ? kd(wars.kills, wars.deaths) : '—'),
                tile(t.botsOnline, `${bots.filter(bot => bot.online).length}/${bots.length}`), tile(t.inactive, members.length ? `${idle}/${members.length}` : '—')),
            section(t.hours, rivals.hours.length ? hourChart(rivals.hours) : el('p', { className: 'note', textContent: t.none })),
            section(t.bots, table([[t.bot, row => row.name], [t.state, row => el('span', { className: row.online ? 'good' : 'bad', textContent: row.online ? `● ${t.online}` : `○ ${t.offline}` })],
                [t.seen, row => when(row.seen)], ['', row => row.receives ? t.receives : '']], bots))
        ];
    },
    wars() {
        return [
            section(t.rivals, table([[t.group, row => row.name], [t.war, row => count(row.wars), 'number'], [t.won, row => count(row.wins), 'number'], [t.rate, rate, 'number'], [t.kd, row => kd(row.kills, row.deaths), 'number'], [t.last, row => when(row.last)]], data.rivals.rivals)),
            section(t.recent, table([[t.date, row => when(row.started_at)], [t.enemy, row => row.enemy_group || '?'], [t.zone, row => row.zone ? `#${row.zone}` : '—'], [t.result, row => outcome(row.won)],
                [t.score, row => `${row.own_kills} : ${row.enemy_kills}`, 'number'], ['MVP', row => row.mvp && row.mvp !== '?' ? row.mvp : '—']], data.wars.recent))
        ];
    },
    players() {
        return [section(t.players, filtered([[t.player, row => row.player], [t.war, row => count(row.wars), 'number'], [t.won, row => count(row.wins), 'number'], [t.kills, row => count(row.kills), 'number'], [t.assists, row => count(row.assists), 'number'],
            [t.deaths, row => count(row.deaths), 'number'], [t.kd, row => kd(row.kills, row.deaths), 'number'], [t.damage, row => count(row.damage), 'number']], data.players, row => row.player))];
    },
    members() {
        return [section(t.members, filtered([[t.player, row => row.name], [t.rank, row => row.rank_name || '—'], [t.role, row => row.role || '—'], [t.lastActive, row => row.last_active || '—'], [t.idle, row => idleDays(row) ?? '—', 'number']],
            data.members, row => `${row.name} ${row.rank_name || ''} ${row.role || ''}`))];
    },
    zones() {
        return [
            section(t.changes, table([[t.date, row => when(row.changed_at)], [t.zone, row => `#${row.zone}`], [t.from, row => row.old_group], [t.to, row => row.new_group], [t.source, row => t.bySource[row.source] || row.source]], data.changes)),
            section(t.owners, filtered([[t.zone, row => `#${row.zone}`], [t.owner, row => row.group_name], [t.since, row => when(row.since)], [t.seen, row => when(row.seen_at)]], data.owners, row => `#${row.zone} ${row.group_name}`))
        ];
    },
    audit() {
        return [section(t.audit, filtered([[t.date, row => when(row.created_at)], [t.who, row => row.user_name || '—'], [t.command, row => `/${row.command}`], [t.detail, row => row.detail || ''], [t.status, row => row.status]], data.audit, row => `${row.user_name || ''} /${row.command} ${row.detail || ''}`))];
    },
    settings() {
        const message = el('p', { className: 'note', role: 'status' });
        const store = async (key, value) => {
            const done = await call('settings', { key, value }).catch(() => null);
            if (done && done.status === 401) return showMessage(t.needLogin);
            if (!done || !done.body.success) { message.textContent = t.failed; return; }
            if (await load()) $('view').querySelector('[role=status]').textContent = t.saved;
        };
        const row = ([title, hint], control) => el('label', { className: 'setting' }, el('span', {}, title, el('small', { textContent: hint })), control);
        const toggle = key => {
            const box = el('input', { type: 'checkbox', checked: data.settings[key] });
            box.addEventListener('change', () => store(key, box.checked));
            return row(t[key], box);
        };
        const choose = (key, text, options) => {
            const select = el('select', {}, ...options.map(([value, label]) => el('option', { value, textContent: label, selected: value === data.settings[key] })));
            select.addEventListener('change', () => store(key, select.value));
            return row(text, select);
        };
        return [section(t.settings, toggle('warAlertEnabled'), toggle('weeklyReportEnabled'), toggle('groupChatEnabled'),
            choose('lang', t.language, [['tr', 'Türkçe'], ['en', 'English']]), choose('bot', t.receiver, [['', t.auto], ...data.bots.map(bot => [bot.id, bot.name])]), message)];
    }
};

async function call(path, body) {
    const response = await fetch(path, body ? { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) } : {});
    return { status: response.status, body: await response.json() };
}

function showMessage(text) {
    $('bar').hidden = true;
    $('view').replaceChildren(el('p', { className: 'note', textContent: text }));
}

function draw() {
    const tab = TABS.includes(location.hash.slice(1)) ? location.hash.slice(1) : TABS[0];
    document.documentElement.lang = data.lang;
    document.title = data.group ? `${data.group} — Panel` : 'RakSAMP Panel';
    $('group').textContent = data.group || 'RakSAMP';
    $('logout').textContent = t.logout;
    $('tabs').replaceChildren(...TABS.map(name => {
        const button = el('button', { type: 'button', role: 'tab', ariaSelected: String(name === tab), textContent: t[name] });
        button.addEventListener('click', () => { location.hash = name; });
        return button;
    }));
    $('days').ariaLabel = t.date;
    $('days').replaceChildren(...[7, 30, 90, 365].map(days => el('option', { value: days, textContent: t.days(days), selected: days === data.days })));
    $('view').replaceChildren(...VIEWS[tab]());
    $('bar').hidden = false;
}

async function load(days = data ? data.days : 30) {
    try {
        const answer = await call(`data?days=${days}`);
        if (answer.status === 401) { showMessage(t.needLogin); return false; }
        if (!answer.body.success) throw new Error(answer.body.errorCode);
        data = answer.body;
        t = TEXT[data.lang];
        draw();
        return true;
    } catch (error) { console.error(error); showMessage(t.offlineError); return false; }
}

async function open() {
    const token = /^#login=([\w-]+)$/.exec(location.hash)?.[1];
    $('message').textContent = t.loading;
    if (token) {
        history.replaceState(null, '', location.pathname); // the token must not stay in the history
        const answer = await call('login', { token }).catch(() => null);
        if (!answer || !answer.body.success) return showMessage(answer && answer.status === 401 ? t.badLogin : t.offlineError);
    }
    return load();
}

window.addEventListener('hashchange', () => { if (location.hash.startsWith('#login=')) open(); else if (data) draw(); });
$('days').addEventListener('change', () => load(Number($('days').value)));
$('logout').addEventListener('click', async () => { await call('logout', {}).catch(() => null); data = null; showMessage(t.needLogin); });
open();

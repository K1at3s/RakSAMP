// Weekly report: sent on Monday from 10:00 (Turkish time) about the week that ended the night before.
const { EmbedBuilder } = require('discord.js');
const { summarizeRivals, percent } = require('./rivals');
const { readRoster, DAY } = require('./memberActivity');
const { ratio } = require('./warHistory');
const { groupKey } = require('./zoneHistory');

const HOUR = 3600000, WEEK = 7 * DAY;
const TURKEY = 3 * HOUR; // no daylight saving time since 2016
const SEND_FROM = 10 * HOUR, SEND_FOR = 24 * HOUR; // later than that the report is skipped

// Monday 00:00 in Turkey of the week that contains now.
function weekStart(now) {
    const local = new Date(now + TURKEY);
    return Date.UTC(local.getUTCFullYear(), local.getUTCMonth(), local.getUTCDate() - (local.getUTCDay() + 6) % 7) - TURKEY;
}

function dueWeek(now) {
    const start = weekStart(now);
    return now >= start + SEND_FROM && now < start + SEND_FROM + SEND_FOR ? { from: start - WEEK, to: start, key: new Date(start + TURKEY).toISOString().slice(0, 10) } : null;
}

async function collect(db, guild, from, to, now = Date.now()) {
    const wars = await db.execute(
        'SELECT enemy_group, zone, won, own_kills, enemy_kills, started_at FROM war_results WHERE guild_id=? AND ended_at IS NOT NULL AND started_at>=? AND started_at<?',
        [guild.guildId, new Date(from - WEEK), new Date(to)]);
    const players = await db.execute(
        `SELECT p.player AS player, COUNT(*) AS wars, SUM(p.kills) AS kills, SUM(p.deaths) AS deaths
         FROM war_player_stats p JOIN war_results r ON r.hwid=p.hwid AND r.war_id=p.war_id
         WHERE r.guild_id=? AND r.started_at>=? AND r.started_at<? GROUP BY p.player ORDER BY kills DESC, player LIMIT 5`,
        [guild.guildId, new Date(from), new Date(to)]);
    const own = groupKey(guild.groupName);
    const zones = own ? await db.execute('SELECT zone, old_group, new_group FROM zone_changes WHERE changed_at>=? AND changed_at<? ORDER BY changed_at', [new Date(from), new Date(to)]) : [];
    const members = await readRoster(db, guild.guildId);
    const thisWeek = war => +new Date(war.started_at) >= from;
    return {
        from, to, players,
        week: summarizeRivals(wars.filter(thisWeek)),
        before: summarizeRivals(wars.filter(war => !thisWeek(war))).total,
        gained: zones.filter(row => groupKey(row.new_group) === own).map(row => row.zone),
        lost: zones.filter(row => groupKey(row.old_group) === own).map(row => row.zone),
        members: members.length,
        readAt: members.length ? Math.max(...members.map(member => +new Date(member.updated_at))) : null,
        inactive: members.filter(member => member.last_active_at && now - new Date(member.last_active_at) >= WEEK).map(member => member.name)
    };
}

const worthSending = report => !!(report.week.total || report.gained.length || report.lost.length);

function render(report, guild, isTr) {
    const T = (tr, en) => isTr ? tr : en;
    const date = at => new Date(at).toLocaleDateString(isTr ? 'tr-TR' : 'en-GB', { timeZone: 'Europe/Istanbul', day: 'numeric', month: 'long' });
    const { total, rivals } = report.week;
    const summary = entry => T(`${entry.wars} savaş, ${entry.wins} galibiyet (%${percent(entry)})`, `${entry.wars} wars, ${entry.wins} won (${percent(entry)}%)`);
    const embed = new EmbedBuilder().setColor(0x2980B9).setTimestamp()
        .setTitle(`📅 ${T('Haftalık Rapor', 'Weekly Report')}${guild.groupName ? ` — ${guild.groupName}` : ''}`.slice(0, 256))
        .setDescription(`${date(report.from)} – ${date(report.to - 1)}`)
        .addFields({ name: `⚔️ ${T('Savaşlar', 'Wars')}`, value: (total ? `**${summary(total)}**\nK/D ${total.kills}:${total.deaths} (${ratio(total.kills, total.deaths)})` : T('Kayıtlı savaş yok.', 'No recorded war.'))
            + (report.before ? `\n${T('Önceki hafta', 'Week before')}: ${summary(report.before)}` : '') });
    if (report.players.length) embed.addFields({ name: `🏅 ${T('En iyi oyuncular', 'Best players')}`, value: report.players.map((row, i) =>
        `${['🥇', '🥈', '🥉'][i] || `${i + 1}.`} **${row.player}** — ${Number(row.kills)} ${T('öldürme', 'kills')} · K/D ${ratio(Number(row.kills), Number(row.deaths))} · ${Number(row.wars)} ${T('savaş', 'wars')}`).join('\n') });
    if (rivals.length) embed.addFields({ name: `🎯 ${T('Rakipler', 'Rivals')}`, value: rivals.slice(0, 5).map(rival => `**${rival.name}** — ${rival.wins}/${rival.wars}`).join('\n'), inline: true });
    const zones = list => list.slice(0, 20).map(zone => `#${zone}`).join(' ') + (list.length > 20 ? ' …' : '');
    if (report.gained.length || report.lost.length) embed.addFields({ name: `🗺️ ${T('Bölgeler', 'Zones')}`, inline: true, value:
        `🟢 ${T('Kazanılan', 'Gained')}: ${report.gained.length} ${zones(report.gained)}\n🔴 ${T('Kaybedilen', 'Lost')}: ${report.lost.length} ${zones(report.lost)}` });
    if (report.members) embed.addFields({ name: `💤 ${T('7+ gündür girmeyenler', 'Inactive for 7+ days')}: ${report.inactive.length}/${report.members}`, value:
        ((report.inactive.slice(0, 15).join(', ') + (report.inactive.length > 15 ? ' …' : '')) || T('Herkes aktif.', 'Everyone is active.')).slice(0, 900)
            + `\n${T('Üye listesi', 'Member list')}: <t:${Math.floor(report.readAt / 1000)}:R>` });
    return embed;
}

// Called every few minutes. The week is claimed in the database first, so a restart or a second backend never sends it twice.
function createWeeklyReports({ db, Guild, send, now = () => Date.now() }) {
    return async function check() {
        const week = dueWeek(now());
        if (!week) return 0;
        let sent = 0;
        for (const { guild_id: guildId } of await db.query('SELECT guild_id FROM guilds')) {
            const guild = await Guild.findOne({ guildId });
            const field = guild?.zoneWarChannelId ? 'zoneWarChannelId' : 'botCommandsChannelId';
            if (!guild?.[field] || guild.weeklyReportEnabled === false || guild.weeklyReportWeek === week.key) continue;
            try {
                const report = await collect(db, guild, week.from, week.to, now());
                const claim = await db.execute('UPDATE guilds SET weekly_report_week=? WHERE guild_id=? AND (weekly_report_week IS NULL OR weekly_report_week<>?)', [week.key, guildId, week.key]);
                if (claim.affectedRows !== 1 || !worthSending(report)) continue;
                if (await send(guild, field, { embed: render(report, guild, guild.lang === 'tr'), allowedMentions: { parse: [] } })) sent++;
                else await db.execute('UPDATE guilds SET weekly_report_week=NULL WHERE guild_id=? AND weekly_report_week=?', [guildId, week.key]); // Discord was unreachable: try again
            } catch (err) { console.error(`Haftalik rapor gonderilemedi (guild=${guildId}):`, err.message); }
        }
        return sent;
    };
}

module.exports = { createWeeklyReports, collect, render, dueWeek, weekStart, WEEK };

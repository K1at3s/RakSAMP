# RakSAMP — UIF Group Bot

[**English**](README_EN.md) | [**Türkçe**](README.md)

RakSAMP is an automated group bot for the **UIF (United Islands Freeroam)** server. Built on a SA-MP fake client base, it integrates with a Node.js/Discord backend.

**Bot:** `hakixld` — automatic zone scanning, war tracking, group tag harvesting, Discord integration.

---

## 🎮 Features

- **Automatic zone scanning** — teleports to flashing zones one by one and learns ownership via `/gzinfo`, persisting an ownership map to MySQL (`gangs` table). Normal rounds scan unknown zones only; every 4th round is a full check.
- **Group tag harvest (`?zgrp` / `?tagscan`)** — collects missing short tags through the `/groups` + `/gstats <ID>` chain and writes them to the DB. **Off by default**; triggered manually.
- **War tracking** — zone war start/end, `?gzt` threshold-crossing countdown (10/3/1 guaranteed), kill-list textdraw collection + Discord embed.
- **Kill list embed** — won/lost title, red vs blue teams + tags, two aligned boxes (Name/K/A/D/DMG + Total), ⭐ MVP, 🎯 Top Feeder and ⚡ First Blood (first kill in the GZ, with weapon + distance).
- **Discord integration** — group chat bridge, interactive `/grole` `/grank` menus, per-user welcome, admin/war logs, `?post` group log embed.
- **UIF login fix** — GTA-client format dialog submit (BYTE length), logging into the real account without falling into a tmp account.
- **Group name learning** — `/stats` → "Group" button → correct group name read from the second dialog.
- **Virtual world fix** — spawn menu "Freeroam" reply in GTA-client format; the bot spawns in the real freeroam.
- **Security commands** — `?changepass` / `?email` PM-only with whitelisted names, UIF input menu automation.
- **Window** — live log, war clock in the menu row, zone list and map (owner, flashing, bot position, ?zgo/?zsnip/?za buttons), member list, teleports and settings.
- **War history** — every war is stored in MySQL; `/warstats`, `/leaderboard` and a war start alert (`/waralert`).
- **Weekly report** — war results, best players, zones and inactive members are posted to the zone-war channel on Mondays at 10:00 Turkish time (preview it or turn it on and off with `/weeklyreport`).
- **Zone history** — which zone went from whom to whom (`/zonelog`); a message in the zone-war channel when your group loses or gains a zone outside its own wars. A scan only reads flashing zones, so the time is when the change was noticed.
- **Monitoring** — a Discord notice when the bot is silent for two minutes, member activity (`/activity`) and a persistent command log (`/audit`).

---

## 🚀 Setup

1. **MySQL** — create the `raksamp` database (`Discord/schema.sql`); tables are created automatically.
2. **Backend** — copy `Discord/.env.example` to `.env`, set the secret values. In `Discord/` run `npm ci` once, then start with `node server.js` (Node.js 22 or newer). If Windows PowerShell says "running scripts is disabled", type `npm.cmd ci`. The bot token and `RAKSAMP_AES_SECRET` are required; the AES secret must be at least 32 characters.
3. **Client** — run `client/bin/RakSAMPClient.exe`:
   - `RakSAMPClient.xml` — server address, bot name (`hakixld`), `normal_pos` spawn position.
   - On first launch, log in by typing `/login <password>` in the console (the server session is remembered afterwards).
   - The client shuts itself down if the backend is offline.
   - The first start creates `%LOCALAPPDATA%\RakSAMP\device.key`. It identifies the device: do not share it. Without it the device needs a new approval.
   - `owner_names` and `account_admins` list the players who may use `?grole`/`?grank`/`?unlink` and `?changepass`/`?email`.
4. **Discord** — create the log channels with `/setup` (TR: `/kurulum`). Channels are NOT auto-created; only this command creates them. `/setup off` (TR: `/setup kapat`) deletes them.

Update and rollback instructions are included with every release. The bundled `Update-RakSAMPClient.ps1` verifies the checksum and backs up the current EXE before installing (GitHub CLI sign-in required). Example: `./client/Update-RakSAMPClient.ps1 -Project UIF -InstallRoot 'C:\path\to\RakSAMP'`. Use the [diagnostic report tool](client/tests/Create-DiagnosticReport.ps1) to create a privacy-filtered report locally; it is never sent anywhere, and you should review it before sharing.

### Clients on other computers

By default the backend listens on its own computer only (`HOST=127.0.0.1`). If clients run elsewhere, set `HOST=0.0.0.0` in `.env` and open the port in the firewall for their addresses only. The traffic is plain HTTP by default. Turn on HTTPS when it crosses the internet:

1. Run `node make-certificate.js <IP or name of the server>` in `Discord/`. It creates `tls/backend.crt` and the secret `tls/backend.key`.
2. Add the `TLS_CERT_FILE` and `TLS_KEY_FILE` lines it prints to `.env` and restart the backend.
3. In `RakSAMPClient.xml` of every client set `backend_url="https://<address>:3001"` and `backend_certificate="<SHA-256>"`.

The client accepts this certificate only; when it sees another one it stops before the device key or the session is sent. With a certificate Windows already trusts, such as Let's Encrypt, leave `backend_certificate` empty. While HTTPS is on, plain HTTP does not work on that port, so a client on the backend's own computer uses `https://127.0.0.1:3001` too.

### Upgrading

- Update the backend and the client **together**: an old client cannot connect to the new backend (HTTP 426), and an old backend lacks routes the new client uses.
- Run `npm ci` in `Discord/` after updating; the backend starts with `node server.js`.
- Approved devices need no new approval; their device key is stored on the first connection. Start your own clients right after the update.
- New tables and columns are added when the backend starts; take a backup first anyway.

### Web panel

Wars, players, members, zones, the command log and a few settings in the browser. Off by default.

1. To use it on the backend's own computer only, set `PANEL_URL=http://localhost:3001` in `.env` (`https://localhost:3001` when HTTPS is on). To open it from elsewhere, turn on HTTPS as described above first and set `PANEL_URL=https://<address>:3001`.
2. Restart the backend, use `/panel` on Discord and open the link. It works once, for 5 minutes.

Only people with the Manage Server permission can log in; when it is taken away the session ends within a minute. A session lasts 8 hours and ends when the backend restarts. Logins and changed settings are written to the `/audit` log. With a certificate from `make-certificate.js` the browser shows a warning; to avoid it use a trusted certificate such as Let's Encrypt.

### Automatic database backup

With `BACKUP_HOUR=5` in `.env` the backend writes a backup to `Discord/backups/` at that hour every day and deletes those older than 14 days. If it fails, it reports once in the log channel and tries again every hour. Details and restoring: [BACKUP-RESTORE.md](Discord/BACKUP-RESTORE.md).

### Restarting after a crash

- **Client:** run `client/Watch-RakSAMPClient.ps1` instead of the exe (right click → Run with PowerShell). It starts the client again when it crashes, hangs for two minutes or cannot reach the backend, waiting from 10 seconds up to 5 minutes in between.
- **Backend:** `node supervise.js` instead of `node server.js` in `Discord/`.
- Closing the client window ends the watch too. `Ctrl+C` in the script's window ends only the watch and leaves the client open. Ending the client in Task Manager counts as a crash, so it is started again.
- The script gives up after 10 quick crashes in a row. When a device approval, an update or a settings fix is needed it stops at once and writes the reason to `client/bin/logs/watch.log`.
- It keeps the 10 newest crash files (`.dmp`) in `client/bin/logs` and deletes older ones (`-KeepDumps 0` keeps all).
- Nothing is registered with Windows. To start it at logon, put a shortcut to the script into the `shell:startup` folder.

For MySQL backup and restore commands, see [`Discord/BACKUP-RESTORE.md`](Discord/BACKUP-RESTORE.md).

---

## ⌨️ In-Game Commands (group chat)

All commands are typed with the `?` prefix in the group chat. Messages prefixed with `!` are forwarded to Discord.

### General
| Command | Description |
|---------|-------------|
| `?help` | Command list |
| `?test` | Bot alive check |
| `?info` | Bot version info |
| `?disc` | Discord server invite |
| `?tr` / `?en` | Switch bot language Turkish/English |
| `?m` | Test message |

### Player / Stats
| Command | Description |
|---------|-------------|
| `?ping` | Ping check |
| `?w` | War help (Discord @here, 3 min cooldown, localized) |
| `?pl [id]` | Player stats (packetloss/FPS/ping) |
| `?gst` | Current zone + active player count |
| `?gstats [id]` | Group stats (sent to Discord) |
| `?astats <id>` | Account stats |
| `?alog <id>` | Admin log summary |
| `?az` | Free zone info |

### Zone / Scan
| Command | Description |
|---------|-------------|
| `?zlist` / `?zwho` | Current zone info (/gzinfo) |
| `?zscan on/off` | Automatic zone scanning on/off |
| `?zgo <#N\|tag\|name>` | Teleport to zone, wait 40s, return |
| `?za` / `?zattack` | Zone attack (/gz) |
| `?zsnip [zone]` | Zone sniper (attacks /gz when war ends, Co-Leader permission). A new target cancels the previous chain |
| `?zf` | Flashing zone distribution + scan unknowns |

### Group / Tag
| Command | Description |
|---------|-------------|
| `?zgrp` | Group tag harvest (manual scan) |
| `?tagscan` | Alias for `?zgrp` |
| `?tag <name> <tag>` | Manually save a group tag (local + DB) |
| `?gname` | Re-learn the group name |
| `?grole <name> <memb\|co>` | In-game role change (Member/Co-Leader) |
| `?grank <name> <rank>` | In-game rank change |

### War
| Command | Description |
|---------|-------------|
| `?gzt on/off/time` | War countdown announcements (threshold-crossing) |
| `?gz` / `?gz2` | Join war / call backup |
| `?post [reason]` | Log the last group action as a Discord embed (30s reason window) |

### Security (PM-only, names in `account_admins`)
| Command | Description |
|---------|-------------|
| `?changepass` | UIF password change (input menu automation, confirm with `/r`) |
| `?email` | UIF email change |

### Settings
| Command | Description |
|---------|-------------|
| `?greet on/off` | Welcome messages |
| `?welcomemsg <name> <msg>` | Per-user welcome message |
| `?gm <msg>` | Global welcome message alias |
| `?discordchat on/off` | Discord group chat bridge |
| `?guildid <id>` | Bind HWID to Discord server |

---

## 🤖 Discord Slash Commands

`/grole`, `/grank`, `/gkick`, and `/ginv` update the same reply as they progress:
**Queued → Delivered → Processing → Completed / Failed / No result received**.
Completion requires a game system event matching the bot, target, action, and requested role/rank.
For invites, completion confirms the invitation was sent, not that the player accepted it.
Concurrent group actions are rejected as busy; missing members or role/rank options report a failure.
The client waits 60 seconds for confirmation; the backend waits up to 120 seconds in total.
A timeout does not prove the action failed: check the game before retrying. Expired queued commands
are not executed later. Deploy the updated backend and rebuilt client together.

Kill lists carry a bot-specific HWID, captured own group, both teams, zone and unique war ID.
Captured team names cannot be overwritten by the next war. Unknown outcomes, stale scoreboards,
wrong-group results and duplicate submissions are rejected. Legacy HWIDs linked to multiple guilds
are ambiguous and cannot route events; use the bot-specific HWIDs. Update both clients and backend
together. Failed `?tr` / `?en` saves retain the local language and retry instead of reverting it.

Use `/unlink [hwid]` in Discord or `?unlink` in game to remove Discord linking without leaving
the game group. The in-game command requires the bot/console or group leadership. Confirmed
departure/removal of the bot (or group deletion) also unlinks automatically; other members leaving
do not. An explicitly sent `/gleave` automatically confirms its leave dialog with **0 = Yes**
(**1 = No**), then waits for the actual game exit event. Failed unlink requests retry every five
seconds while the bridge is paused. Both the backend and client must be updated.

Command names are localized per server language (English base, Turkish localization).

| Command (EN / TR) | Description |
|-------|-------------|
| `/link <hwid>` | Link a HWID to this Discord server (admin) |
| `/unlink <hwid>` | Remove the link (admin) |
| `/setup` / `/kurulum` | Create channels (empty) / delete (`off`) (admin) |
| `/setchannel` / `/kanalayarla` | Channel assignment: war, gstats, group-chat, zone-war, backup, group-log, bot-commands; HWID/license notifications use only the owner's fixed central channel |
| `/help` / `/yardim` | Command list; `share:true` posts it to the bot-commands channel |
| `/gstats [group_id]` | Group stats (fetched from the game, ephemeral) |
| `/stats [id]` | Group/player stats (blank = own) |
| `/astats <account_id>` | Account stats |
| `/admins` | Online admin list |
| `/alog <player\|id>` | Admin punishment history (ban/mute/kick) |
| `/glog <player\|id>` | Group role/rank change history |
| `/oyuncu <name\|id>` | Cached packetloss/FPS/ping values (age-stamped) |
| `/bolge <group\|tag>` | Group tag + owned zones (DB `gangs`) |
| `/botdurum` | Bot record: group name + zscan/gzt/zgrp state (DB `bots`) |
| `/send <command>` | Send a free-form command/message in-game (admin) |
| `/pm <player> <message>` / `/mesaj` | Private message to a player; the reply comes back ephemeral |
| `/duyuru <message>` | Broadcast to the group chat (stays in-game, not mirrored to the bridge channel) |
| `/backup <group> [message]` | Emergency call (@here) |
| `/zonewar ...` | Manual ZONE WAR notification |
| `/grole [name] [role]` | Give a member a role (Member/Co-Leader) — interactive member/role picker |
| `/grank [name] [rank]` | Give a member a rank — interactive member/rank picker |
| `/gkick [name] [reason]` | Kick a member — reason modal + paginated list + dialog automation |
| `/ginv <id>` | Invite a player to the group (`/ginvite id`) |
| `/gmembers` | Member list + VIP harvest → Google Sheets roster |
| `/dil <tr\|en>` | Bot language (embeds + in-game announcements; the client syncs within 2s) |
| `/kopru [on\|off]` | Discord ↔ in-game group chat bridge |
| `/zscan [on\|off\|sn]` | Automatic zone scan (`sn` = one-shot full verify) |
| `/gzt [on\|off\|time]` | Zone-war countdown announcements |
| `/gname` | Re-learn the group name |
| `/setallowedrole [role]` | Allowed role for group commands (blank = managers only) |
| `/warstats [days] [player]` / `/savasgecmisi` | Recorded wars: result, score, player totals |
| `/leaderboard [days] [sort]` / `/siralama` | Ranks members by their war results |
| `/weeklyreport [state]` / `/haftalikrapor` | Summary of the last 7 days; turns the Monday report on or off (manager) |
| `/zonelog [days] [zone] [group]` / `/bolgegecmisi` | Zones that changed hands, last known owner of a zone |
| `/rivals [days] [group]` / `/rakipler` | Win rate per enemy group; busiest war hours, days and zones |
| `/waralert [state] [role]` / `/savasuyari` | Message sent to the zone-war channel when a war starts; off also stops the zone loss messages (manager) |
| `/activity [days]` / `/aktiflik` | Members who have not been in game lately (from the last `/gmembers` list; allowed role or manager) |
| `/bots [select]` / `/botlar` | Linked bots; selects the one that receives commands (allowed role or manager) |
| `/panel` | One-time link to the web panel (manager) |
| `/audit` / `/denetim` | Who used which command and its result; kept for 90 days (manager) |
| `/remote` / `/uzaktan` | Client status, recent logs and connection settings (manager) |

---

## 🗄️ Database (MySQL `raksamp`)

| Table | Description |
|-------|-------------|
| `gangs` | Group name (PK), tag, zones JSON — persistent zone ownership map |
| `bots` | Per-bot settings: group_name, zscan/gzt/zgrp on-off |
| `licenses` | HWID licenses + welcome message/enabled |
| `welcome_per_user` | Per-user welcome messages (hwid + name) |
| `guilds` | Discord server settings (channels, allowed_role_id, lang) |
| `players` | Player stats cache (packetloss/FPS/ping) |
| `admin_logs` | Admin action logs |
| `group_logs` | Group role change logs |
| `roster_messages` | Roster link message posted/edited on `/gmembers` completion |
| `war_results` / `war_player_stats` | War history and K/A/D/DMG per player |
| `group_members` | Last member list (read by `/activity`) |
| `command_audit` | Discord command log (90 days) |

---

## 📁 Project Structure

```
client/           C++ client (RakSAMPClient.exe + XML config)
  src/            netrpc.cpp, Security.cpp, cmds.cpp, main.cpp...
  bin/            RakSAMPClient.exe, RakSAMPClient.xml, group_colors.txt
raknet/           RakNet + SA-MP RPC layer (SAMPRPC.cpp)
Discord/          Node.js backend (server.js, db.js, commands/, models/)
CHANGELOG.md      Version history (Turkish + English)
```

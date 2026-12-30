/*
	Updated to 0.3.7 by P3ti
*/

#include "main.h"
#include "ReplayHooks.h"
#include "Security.h"

extern PLAYER_SPAWN_INFO SpawnInfo;
extern int iDrunkLevel, iMoney, iLocalPlayerSkin;


bool g_frSentOnce = false;

extern BOOL bIsSpectating;

// following functions
void onFootUpdateAtNormalPos()
{
	ONFOOT_SYNC_DATA ofSync;
	memset(&ofSync, 0, sizeof(ONFOOT_SYNC_DATA));

	ofSync.byteHealth = (BYTE)settings.fPlayerHealth;
	ofSync.byteArmour = (BYTE)settings.fPlayerArmour;
	ofSync.fQuaternion[3] = settings.fNormalModeRot;
	ofSync.vecPos[0] = settings.fNormalModePos[0];
	ofSync.vecPos[1] = settings.fNormalModePos[1];
	ofSync.vecPos[2] = settings.fNormalModePos[2];

	SendOnFootFullSyncData(&ofSync, 0, -1);

	AIM_SYNC_DATA aimSync;
	memset(&aimSync, 0, sizeof(AIM_SYNC_DATA));

	playerInfo[g_myPlayerID].aimData.byteCamMode = 4;
	playerInfo[g_myPlayerID].aimData.vecAimf1[0] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimf1[1] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimf1[2] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimPos[0] = settings.fNormalModePos[0];
	playerInfo[g_myPlayerID].aimData.vecAimPos[1] = settings.fNormalModePos[1];
	playerInfo[g_myPlayerID].aimData.vecAimPos[2] = settings.fNormalModePos[2];

	SendAimSyncData(0, 0, -1);
}

void onFootUpdateFollow(PLAYERID followID)
{
	ONFOOT_SYNC_DATA ofSync;
	memset(&ofSync, 0, sizeof(ONFOOT_SYNC_DATA));
	SendOnFootFullSyncData(&ofSync, 0, followID);
	SendAimSyncData(0, 0, followID);
}

DWORD inCarUpdateTick = ClientTick();
void inCarUpdateFollow(PLAYERID followID, VEHICLEID withVehicleID)
{
	if(playerInfo[g_myPlayerID].iAreWeInAVehicle)
	{
		INCAR_SYNC_DATA icSync;
		memset(&icSync, 0, sizeof(INCAR_SYNC_DATA));
		icSync.VehicleID = withVehicleID;
		SendInCarFullSyncData(&icSync, 0, followID);
		SendAimSyncData(0, 0, followID);
	}

	if(inCarUpdateTick && inCarUpdateTick < (ClientTick() - 10000))
	{
		if(!playerInfo[g_myPlayerID].iAreWeInAVehicle)
		{
			if(playerInfo[followID].incarData.VehicleID == (VEHICLEID)-1)
				return;

			SendEnterVehicleNotification((VEHICLEID)settings.iFollowingWithVehicleID, 0);
			playerInfo[g_myPlayerID].iAreWeInAVehicle = 1;
			inCarUpdateTick = 0;
		}

		inCarUpdateTick = ClientTick();
	}
	else
	{
		if(!playerInfo[g_myPlayerID].iAreWeInAVehicle)
			onFootUpdateFollow(followID);
	}
}

void spectatorUpdate()
{
	SPECTATOR_SYNC_DATA spSync;
	memset(&spSync, 0, sizeof(SPECTATOR_SYNC_DATA));

	spSync.vecPos[0] = settings.fNormalModePos[0];
	spSync.vecPos[1] = settings.fNormalModePos[1];
	spSync.vecPos[2] = settings.fNormalModePos[2];

	SendSpectatorData(&spSync);

	AIM_SYNC_DATA aimSync;
	memset(&aimSync, 0, sizeof(AIM_SYNC_DATA));

	playerInfo[g_myPlayerID].aimData.byteCamMode = 4;
	playerInfo[g_myPlayerID].aimData.vecAimf1[0] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimf1[1] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimf1[2] = 0.1f;
	playerInfo[g_myPlayerID].aimData.vecAimPos[0] = settings.fNormalModePos[0];
	playerInfo[g_myPlayerID].aimData.vecAimPos[1] = settings.fNormalModePos[1];
	playerInfo[g_myPlayerID].aimData.vecAimPos[2] = settings.fNormalModePos[2];

	SendAimSyncData(0, 0, -1);
}

int sampConnect(char *szHostname, int iPort, char *szNickname, char *szPassword, RakClientInterface *pRakClient)
{
	if (!iAreWeConnected) Log("Connecting to %s:%d..", szHostname, iPort);

	strcpy(g_szNickName, szNickname);
	if(pRakClient == NULL) return 0;

	// Oturum durumunu sifirla (grup/war/welcome/dialog bekleyicileri)
	g_myGroupId = "";
	g_myGroupName = "";
	g_enemyGroupName = "";
	g_inZoneWar = false;
	g_waitingForPNetStats = false;
	g_waitingForGStats = false;
	g_bridgeSuppressEcho = 0;
	g_frSentOnce = false; // yeni oturumda /fr tek gönderim icin flag'i sifirla
	ResetPlayerCache(); // ?pl cache bellekte sifirlanir (kaynak: canli + DB)
	InitGroupColorsFromDisk(); // kalici grup rengi/tag kayitlarini dosyadan yukle

	pRakClient->SetPassword(szPassword);
	return (int)pRakClient->Connect(szHostname, iPort, 0, 0, 5);
}

void sampDisconnect(int iTimeout)
{
	if(pRakClient == NULL) return;

	Log("Disconnected.");

	if(iTimeout)
		pRakClient->Disconnect(0);
	else
		pRakClient->Disconnect(500);
}

void sampRequestClass(int iClass)
{
	if(pRakClient == NULL) return;

	RakNet::BitStream bsSpawnRequest;
	bsSpawnRequest.Write(iClass);
	pRakClient->RPC(&RPC_RequestClass, &bsSpawnRequest, HIGH_PRIORITY, RELIABLE, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
}

void sampSpawn()
{
	if(pRakClient == NULL) return;

	if(iSpawned == 0 && settings.iNormalModePosForce == 0)
	{
		iLocalPlayerSkin = SpawnInfo.iSkin;
		settings.fNormalModePos[0] = SpawnInfo.vecPos[0];
		settings.fNormalModePos[1] = SpawnInfo.vecPos[1];
		settings.fNormalModePos[2] = SpawnInfo.vecPos[2];
		settings.fNormalModeRot = SpawnInfo.fRotation;
	}
	
	RakNet::BitStream bsSendRequestSpawn;
	pRakClient->RPC(&RPC_RequestSpawn, &bsSendRequestSpawn, HIGH_PRIORITY, RELIABLE, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);

	RakNet::BitStream bsSendSpawn;
	pRakClient->RPC(&RPC_Spawn, &bsSendSpawn, HIGH_PRIORITY, RELIABLE, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
	
	bIsSpectating = 0;

	// Freeroam'a gecis: /fr'yi BURADA gönderme. Bu erken asama (login/auth oncesi) sunucuyu
	// cok erken tetikler ve g_frSentOnce bayragi yutar; gercek spawn onayi gelince (/fr'nin
	// gönderilmesi gereken an) SpawnConfirmed'da gönderilmelidir. Bakiniz: netrpc.cpp SpawnConfirmed.
	Log("You have been spawned!");
}

// By default a text that does not fit an *_s buffer ends the process, and much of that text
// comes from other players. The CRT leaves the buffer empty; keep the bot running.
static void __cdecl OnInvalidParameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t) {
	static DWORD last = 0;
	if(last && GetTickCount() - last < 60000) return;
	last = GetTickCount();
	Log("[CRT] A text did not fit its buffer and was dropped.");
}
void InstallCrtGuard() { _set_invalid_parameter_handler(OnInvalidParameter); }

void sendServerCommand(char *szCommand)
{
    if(ClientReplay().enabled) { ClientReplay().commands.push_back(szCommand ? szCommand : ""); return; }
    if(!_stricmp(szCommand, "/gleave")) MarkGroupLeaveRequest();
	if (!strnicmp(szCommand+1, "rcon", 4))
	{
		RakNet::BitStream bsSend;
		bsSend.Write((BYTE)ID_RCON_COMMAND);
		DWORD len = strlen(szCommand+4);
		if (len > 0) {	
			bsSend.Write(len);
			bsSend.Write(szCommand+6, len);
		} else {
			bsSend.Write(len);
			bsSend.Write(szCommand+5, len);
		}
		pRakClient->Send(&bsSend, HIGH_PRIORITY, RELIABLE, 0);
	}
	else
	{
		RakNet::BitStream bsParams;
		int iStrlen = strlen(szCommand);
		bsParams.Write(iStrlen);
		bsParams.Write(szCommand, iStrlen);
		pRakClient->RPC(&RPC_ServerCommand, &bsParams, HIGH_PRIORITY, RELIABLE, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
	}
}

// --- Cikis chat kuyrugu: botun attigi TUM mesajlar 5 sn arayla gider (flood yok).
#define CHAT_OUT_INTERVAL_MS 1000
#define CHAT_OUT_QUEUE_MAX 16
static char g_chatOutQueue[CHAT_OUT_QUEUE_MAX][300];
static int g_chatOutCount = 0;
static DWORD g_lastChatOutTick = 0;

// --- UTF-8/cp1254 donusum yardimcilari (Turkce karakterler) ---
// Log: cp1254 -> UTF-8 (dosya modern editorlerde okunur).
// Chat gönderimi: UTF-8 -> cp1254 (oyun cp1254 bekler; DB/Discord kaynakli
// mesajlar UTF-8'dir, kaynak literal/game metni cp1254'tur - akilli gecer).
static bool IsValidUtf8(const char *s)
{
	if(!s) return false;
	int n = (int)strlen(s);
	for(int i = 0; i < n; i++)
	{
		unsigned char c = (unsigned char)s[i];
		if(c < 0x80) continue;
		int len;
		if((c & 0xE0) == 0xC0) len = 2;
		else if((c & 0xF0) == 0xE0) len = 3;
		else if((c & 0xF8) == 0xF0) len = 4;
		else return false;
		if(i + len > n) return false;
		for(int j = 1; j < len; j++)
			if(((unsigned char)s[i+j] & 0xC0) != 0x80) return false;
		i += len - 1;
	}
	return true;
}

void SmartToUtf8(const char *in, char *out, int outSz)
{
	if(!in || !out || outSz <= 0) return;
	if(IsValidUtf8(in)) { strncpy_s(out, outSz, in, outSz - 1); return; }
	// Karisik encoding: gecerli UTF-8 dizileri aynen gecer, diger baytlar cp1254'ten cevrilir.
	// (oyun cp1254 + DB/Discord UTF-8 ayni bufferda olabilir; tek tip varsayim bozuyordu)
	int oi = 0;
	int n = (int)strlen(in);
	for(int i = 0; i < n && oi < outSz - 1;)
	{
		unsigned char c = (unsigned char)in[i];
		int len = 0;
		if(c < 0x80) len = 1;
		else if((c & 0xE0) == 0xC0) len = 2;
		else if((c & 0xF0) == 0xE0) len = 3;
		else if((c & 0xF8) == 0xF0) len = 4;
		bool ok = (len > 1 && i + len <= n);
		for(int j = 1; ok && j < len; j++)
			if(((unsigned char)in[i+j] & 0xC0) != 0x80) ok = false;
		if(ok)
		{
			for(int j = 0; j < len && oi < outSz - 1; j++) out[oi++] = in[i+j];
			i += len;
		}
		else
		{
			wchar_t w = 0;
			if(MultiByteToWideChar(1254, 0, in + i, 1, &w, 1) == 1)
			{
				char tmp[4] = {0};
				int ul = WideCharToMultiByte(CP_UTF8, 0, &w, 1, tmp, sizeof(tmp), NULL, NULL);
				for(int j = 0; j < ul && oi < outSz - 1; j++) out[oi++] = tmp[j];
			}
			i++;
		}
	}
	out[oi] = 0;
}

void SmartToCp1254(const char *in, char *out, int outSz)
{
	if(!in || !out || outSz <= 0) return;
	if(!IsValidUtf8(in)) { strncpy_s(out, outSz, in, outSz - 1); return; }
	int wlen = MultiByteToWideChar(CP_UTF8, 0, in, -1, NULL, 0);
	if(wlen > 0)
	{
		wchar_t *w = (wchar_t*)malloc(wlen * sizeof(wchar_t));
		MultiByteToWideChar(CP_UTF8, 0, in, -1, w, wlen);
		int clen = WideCharToMultiByte(1254, 0, w, -1, NULL, 0, NULL, NULL);
		if(clen > 0 && clen <= outSz)
		{
			WideCharToMultiByte(1254, 0, w, -1, out, clen, NULL, NULL);
			free(w);
			return;
		}
		free(w);
	}
	strncpy_s(out, outSz, in, outSz - 1);
}

void ResetChatOutQueue() { g_chatOutCount = 0; g_lastChatOutTick = 0; }

void ProcessChatOutQueue()
{
	if(g_chatOutCount == 0) return;
	DWORD dwNow = ClientTick();
	if(dwNow - g_lastChatOutTick < CHAT_OUT_INTERVAL_MS) return;

	// En eski mesajı gönder; geri kalanlari sola kaydir.
	RakNet::BitStream bsSend;
	BYTE byteTextLen = (BYTE)strlen(g_chatOutQueue[0]);
	bsSend.Write(byteTextLen);
	bsSend.Write(g_chatOutQueue[0], byteTextLen);
	pRakClient->RPC(&RPC_Chat, &bsSend, HIGH_PRIORITY, RELIABLE, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
	g_lastChatOutTick = dwNow;
	Log("[CHAT] G?nderildi (%d kuyrukta): %s", g_chatOutCount - 1, g_chatOutQueue[0]);

	for(int i = 1; i < g_chatOutCount; i++)
		strcpy_s(g_chatOutQueue[i - 1], sizeof(g_chatOutQueue[0]), g_chatOutQueue[i]);
	g_chatOutCount--;
}

void sendChat(char *szMessage)
{
	// Grup chat komutları (?help, ?w, ?ping, ?pl, ?gst, ?gstats, ?greet, ?welcomemsg,
	// ?gzt, ?discordchat, ?1414, ?gz) ve Discord koprusu (!!<mesaj>): UIF sunucusu
	// kendi mesajımızı (GROUP) olarak geri echo etmedigi icin bu mesajlar ClientMessage
	// yakalamasinda hic tetiklenmez. Bu yuzden oyun ici sohbet kutusundan gelen her
	// mesaj burada lokal islenir. (HandleGroupCommand'in kendi sendChat cevaplari da
	// buraya girer; g_bridgeSuppressEcho ile Discord'a gitmeleri engellenir.)
	if(szMessage && (szMessage[0] == '?' || szMessage[0] == '!'))
	{
		HandleGroupCommand(szMessage, g_myPlayerID);
	}

	// Gönderim artik kuyruktan (5 sn arayla ProcessChatOutQueue). Tasarsa en yenisi
	// dusurulur - anlik acil cevaplar öncelikli olmaz, bot flood yapmaz.
	if(ClientReplay().enabled) { ClientReplay().chats.push_back(szMessage ? szMessage : ""); return; }
	if(!szMessage || !szMessage[0]) return;
	if(g_chatOutCount < CHAT_OUT_QUEUE_MAX)
	{
		strncpy_s(g_chatOutQueue[g_chatOutCount], sizeof(g_chatOutQueue[0]), szMessage, _TRUNCATE);
		g_chatOutCount++;
		Log("[CHAT] Kuyruga eklendi (%d/16): %s", g_chatOutCount, szMessage);
	}
	else
	{
		Log("[CHAT] Cikis kuyrugu dolu, mesaj dusuruldu: %s", szMessage);
	}
}

void sendScmEvent(int iEventType, DWORD dwParam1, DWORD dwParam2, DWORD dwParam3)
{
	RakNet::BitStream bsSend;
	bsSend.Write(iEventType);
	bsSend.Write(dwParam1);
	bsSend.Write(dwParam2);
	bsSend.Write(dwParam3);
	pRakClient->RPC(&RPC_ScmEvent, &bsSend, HIGH_PRIORITY, RELIABLE_SEQUENCED, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
}

void sendDialogResponse(WORD wDialogID, BYTE bButtonID, WORD wListBoxItem, char *szInputResp)
{
	// Input metni uzunlugu WORD (16-bit): UIF, /gstats submit'inde WORD uzunluk bekler
	// (SAMPRPC.cpp gstats akisi ile birebir ayni). BYTE uzunluk spawn menüsü cevabinin
	// yanlis cozumlenmesine yol aciyordu (bot virtual world'de kaliyordu).
	unsigned short respLen = (unsigned short)strlen(szInputResp);
	RakNet::BitStream bsSend;
	bsSend.Write(wDialogID);
	bsSend.Write(bButtonID);
	bsSend.Write(wListBoxItem);
	bsSend.Write(respLen);
	bsSend.Write(szInputResp, respLen);
	pRakClient->RPC(&RPC_DialogResponse, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
}

void sendPickUp(int iPickupID)
{
	RakNet::BitStream bsSend;
	bsSend.Write(iPickupID);
	pRakClient->RPC(&RPC_PickedUpPickup, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
}

void selectTextDraw(int iTextDrawID)
{
	RakNet::BitStream bsSend;
	bsSend.Write(iTextDrawID);
	pRakClient->RPC(&RPC_ClickTextDraw, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, FALSE, UNASSIGNED_NETWORK_ID, NULL);
}

int isPlayerConnected(PLAYERID iPlayerID)
{
	if(iPlayerID < 0 || iPlayerID >= MAX_PLAYERS)
		return 0;

	if(!playerInfo[iPlayerID].iIsConnected)
		return 0;

	return 1;
}

int getPlayerID(char *szPlayerName)
{
	int i;
	for(i = 0; i < MAX_PLAYERS; i++)
	{
		if(playerInfo[i].iIsConnected == 0) continue;

		if(!strcmp(playerInfo[i].szPlayerName, szPlayerName))
			return i;
	}

	return -1;
}

char *getPlayerName(PLAYERID iPlayerID)
{
	if(playerInfo[iPlayerID].iIsConnected && iPlayerID >= 0 && iPlayerID <= MAX_PLAYERS)
		return playerInfo[iPlayerID].szPlayerName;

	return 0;
}

int getPlayerPos(PLAYERID iPlayerID, float *fPos)
{
	if(iPlayerID < 0 || iPlayerID >= MAX_PLAYERS) return 0;

	// Kendi oyuncumuz: kendi ID'si icin WorldPlayerAdd gelmeyebilir (iIsConnected
	// false kalir), ama oyundaysak konumumuz gecerli veridir. Diger oyuncular
	// bagli olmali.
	if(iPlayerID != g_myPlayerID && !playerInfo[iPlayerID].iIsConnected) return 0;

	if(iPlayerID == g_myPlayerID)
	{
		// Kendi pozisyonu sunucudan geri gelmez (kendi sync'imizi biz gönderiyoruz);
		// gercek konum settings.fCurrentPosition'da tutulur.
		if(settings.fCurrentPosition[0] == 0.0f
			&& settings.fCurrentPosition[1] == 0.0f
			&& settings.fCurrentPosition[2] == 0.0f) return 0;
		memcpy(fPos, settings.fCurrentPosition, sizeof(float) * 3);
		return 1;
	}

	memcpy(fPos, playerInfo[iPlayerID].onfootData.vecPos, sizeof(float) * 3);
	return 1;
}

PLAYERID getPlayerIDFromPlayerName(char *szName)
{
	for(int i = 0; i < MAX_PLAYERS; i++)
	{
		if(!playerInfo[i].iIsConnected) continue;
		if(!strcmp(playerInfo[i].szPlayerName, szName))
			return (PLAYERID)i;
	}

	return -1;
}

unsigned short getPlayerCount()
{
	unsigned short count = 0;
	for(int i = 0; i < MAX_PLAYERS; i++)
	{
		if(!playerInfo[i].iIsConnected) continue;
		if(playerInfo[i].byteIsNPC) continue; // NPC'leri sayma, sadece gercek oyuncular
		count++;
	}
	return count;
}

const struct vehicle_entry *gta_vehicle_get_by_id ( int id )
{
	id -= VEHICLE_LIST_ID_START;

	if ( id < 0 || id >= VEHICLE_LIST_SIZE )
		return NULL;

	return &vehicle_list[id];
}

int gen_gpci(char buf[64], unsigned long factor) /* by bartekdvd */
{
	unsigned char out[6*4] = {0};

	static const char alphanum[] =
		"0123456789"
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ";

	for (int i = 0; i < 6*4; ++i)
		out[i] = alphanum[rand() % (sizeof(alphanum) - 1)];

	out[6*4] = 0;

	BIG_NUM_MUL((unsigned long*)out, (unsigned long*)out, factor);

	unsigned int notzero = 0;
	buf[0] = '0'; buf[1] = '\0';

	if (factor == 0) return 1;

	int pos = 0;
	for (int i = 0; i < 24; i++)
	{
		unsigned char tmp = out[i] >> 4;
		unsigned char tmp2 = out[i]&0x0F;
		
		if (notzero || tmp)
		{
			buf[pos++] = (char)((tmp > 9)?(tmp + 55):(tmp + 48));
			if (!notzero) notzero = 1;
		}

		if (notzero || tmp2)
		{
			buf[pos++] = (char)((tmp2 > 9)?(tmp2 + 55):(tmp2 + 48));
			if (!notzero) notzero = 1;
		}
	}
	buf[pos] = 0;

	return pos;
}

void SetStringFromCommandLine(char *szCmdLine, char *szString)
{
	while(*szCmdLine == ' ') szCmdLine++;
	while(*szCmdLine && *szCmdLine != ' ' && *szCmdLine != '-' && *szCmdLine != '/') 
	{
		*szString = *szCmdLine;
		szString++; szCmdLine++;
	}
	*szString = '\0';
}

void useTeleport(int iTeleportID)
{
	if(iTeleportID < 0 || iTeleportID > MAX_TELEPORT_ITEMS - 1)
		return;

	if(settings.TeleportLocations[iTeleportID].bCreated)
	{
		settings.fNormalModePos[0] = settings.TeleportLocations[iTeleportID].fPosition[0];
		settings.fNormalModePos[1] = settings.TeleportLocations[iTeleportID].fPosition[1];
		settings.fNormalModePos[2] = settings.TeleportLocations[iTeleportID].fPosition[2];

		Log("Teleported to %s.", settings.TeleportLocations[iTeleportID].szName);
	}
}

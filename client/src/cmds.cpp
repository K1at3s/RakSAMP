/*
	Updated to 0.3.7 by P3ti
*/

#include "main.h"
#include "Security.h"

int RunCommand(char *szCMD, int iFromAutorun)
{
	// return 0: should run server sided command.
	// return 1: found local command.
	// return 2: local command not found.
	// return 3: exit process.

	if(szCMD[0] == 0x00)
		return 2;

	// Console input ends with CR/LF; commands from other sources do not.
	for(size_t len = strlen(szCMD); len && (szCMD[len - 1] == '\r' || szCMD[len - 1] == '\n'); )
		szCMD[--len] = 0;
	if(szCMD[0] == 0x00)
		return 2;

	if(settings.runMode == RUNMODE_RCON)
	{
		if(!strncmp(szCMD, "login", 5) || !strncmp(szCMD, "LOGIN", 5))
		{
			char *pszPass = &szCMD[6];
			strcpy(settings.szRCONPass, pszPass);
			sendRconCommand(pszPass, 1);
			settings.iRCONLoggedIn = 1;
			Log("RCON password set.");
		}
		else
		{
			if(settings.iRCONLoggedIn)
				sendRconCommand(szCMD, 0);
			else
				Log("RCON password was not set. Type login [password]");
		}

		return 1;
	}

	// DISCORD GRUP CHAT KOPRUSU AC/KAPA (konsol: ?discordchat)
	if(!strncmp(szCMD, "?discordchat", 12) || !strncmp(szCMD, "discordchat", 11))
	{
		ToggleDiscordChat();
		return 1;
	}

	// /gstats, /stats ve /astats komutları: sonucu Discord'a iletmek icin bekleme flag'ini set et
	// (sunucu once ID giriş dialogu (INPUT) gönderir, sonra sonuc dialogunu; ikisini de
	// HandleCapturedDialog isler). Parametre varsa (/gstats 5, /stats 5, /astats 5) o deger
	// ID dialoguna yazilip submit edilir.
	if((!strncmp(szCMD, "/gstats", 7) && (szCMD[7] == '\0' || szCMD[7] == ' ')) ||
	   (!strncmp(szCMD, "/stats", 6) && (szCMD[6] == '\0' || szCMD[6] == ' ')) ||
	   (!strncmp(szCMD, "/astats", 7) && (szCMD[7] == '\0' || szCMD[7] == ' ')))
	{
		g_waitingForGStats = true;
		g_gstatsReqTime = GetTickCount();
		g_gstatsAutoSubmit = (szCMD[1] != 'a'); // /astats haric hepsi kendi grubu
		g_gstatsInput = "";
		g_gstatsRequesterId = "";
		g_gstatsSentFirst = false;

		// Parametreyi cek: "/gstats 5" -> "5"
		const char *pArg = NULL;
		if(szCMD[1] == 'g' && szCMD[7] == ' ') pArg = szCMD + 8;
		else if(szCMD[1] == 's' && szCMD[6] == ' ') pArg = szCMD + 7;
		else if(szCMD[1] == 'a' && szCMD[7] == ' ') pArg = szCMD + 8;
		if(pArg)
		{
			while(*pArg == ' ') pArg++;
			if(*pArg) g_gstatsInput = pArg;
			g_gstatsAutoSubmit = true; // parametre varsa dialogda o deger submit edilir
		}

		const char *pszCmdName = szCMD[1] == 'g' ? "gstats" : (szCMD[1] == 'a' ? "astats" : "stats");
		Log("[GSTATS] /%s komutu yakalandi (param: '%s'), sonuc dialogu Discord'a iletilecek.",
			pszCmdName, g_gstatsInput.c_str());
		sendServerCommand(szCMD);
		return 0;
	}

	// ! ile başlayan mesajlar: gruba normal chat olarak gönder.
	// Boylece oyunda ! ile gruba mesaj atilabilir (Discord koprusune de duser).
	if(szCMD[0] == '!')
	{
		Log("[GROUPCHAT] ! mesaj gruba gonderiliyor: %s", szCMD);
		sendChat(szCMD);
		return 0;
	}

	// ? ile başlayan grup komutları (?zf, ?zgo, ?gzt, ?zgrp...) lokal islenir;
	// chat'e gönderilmez (mute riski + cift işlem). HandleGroupCommand'e ver.
	if(szCMD[0] == '?')
	{
		HandleGroupCommand(szCMD, -1);
		return 1;
	}

	// SERVER CHAT OR COMMAND
	if(szCMD[0] == '/')
		sendServerCommand(szCMD);
	else
		sendChat(szCMD);

	return 0;
}

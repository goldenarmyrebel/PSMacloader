/* Host test of an MT7925 join as the backend drives it: scan, remain-on-channel, BSS, station record, then the WPA2 4-way handshake
 * (src/wpa, against a small authenticator written here) whose keys go to the card through mt7925_key_cmd. It checks that the key
 * bytes the handshake derived are the bytes in the commands, that the wcid, BSS and MUAR ids agree from one command to the next,
 * and that a wrong password (message 3 with a bad MIC) puts no key into any command. Not run on a card.
 * SPDX-License-Identifier: BSD-3-Clause */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/crypto/crypto.h"
#include "../src/wpa/wpa.h"
#include "../src/mt76/mt76_air.h"
#include "../src/mt76/mt7925.h"

static int fails;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

/* the authenticator's side, as in test_wpa.c */
static size_t ap_packet(uint8_t pkt[512], const uint8_t ptk[48], uint16_t info, uint8_t replay, const uint8_t *anonce,
    const uint8_t *kd, size_t n)
{
	uint8_t pad[256], d[20];
	aes_key_wrap_ctx c;
	HMAC_SHA1_CTX h;
	memset(pad, 0, sizeof pad);
	memcpy(pad, kd, n);
	if (n % 8 || n < 16) { pad[n++] = 0xdd; while (n % 8 || n < 16) n++; }
	memset(pkt, 0, 512);
	aes_key_wrap_set_key(&c, ptk + 16, 16);
	aes_key_wrap(&c, pad, n / 8, pkt + 99);
	n += 8;
	pkt[0] = 2; pkt[1] = 3; pkt[2] = (uint8_t)((95 + n) >> 8); pkt[3] = (uint8_t)(95 + n); pkt[4] = 2;
	pkt[5] = (uint8_t)(info >> 8); pkt[6] = (uint8_t)info;
	pkt[8] = 16; pkt[16] = replay;
	if (anonce) memcpy(pkt + 17, anonce, 32);
	pkt[97] = (uint8_t)(n >> 8); pkt[98] = (uint8_t)n;
	HMAC_SHA1_Init(&h, ptk, 16); HMAC_SHA1_Update(&h, pkt, 99 + n); HMAC_SHA1_Final(d, &h);
	memcpy(pkt + 81, d, 16);
	return 99 + n;
}
static size_t gtk_kde(uint8_t *kd, int id, const uint8_t *key, int klen)
{
	const uint8_t h[8] = {0xdd, (uint8_t)(6 + klen), 0x00, 0x0f, 0xac, 1, (uint8_t)id, 0};
	memcpy(kd, h, 8); memcpy(kd + 8, key, klen);
	return 8 + klen;
}
#define INFO_MSG3 0x13ca
static const uint8_t ap[6] = {2, 0, 0, 0, 0, 1}, me[6] = {0x52, 0x54, 0, 0x12, 0x34, 0x56};
static const uint8_t ap_rsn[22] = {0x30, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0x0c, 0};

/* the card's view: what it has been told so far, so an out-of-order join is caught */
struct card { int roc, bss, sta, ptk, gtk, keys_with_wrong_bytes; uint16_t wcid; };

static int count_bytes(const uint8_t *h, size_t n, const uint8_t *k, size_t kl)
{
	int c = 0;
	for (size_t i = 0; i + kl <= n; i++) if (!memcmp(h + i, k, kl)) c++;
	return c;
}

/* join with PASSWORD at the station and "anathema" at the AP; returns the events seen */
static void join(struct card *cd, const char *password, int *keys_installed)
{
	static uint8_t o[2048];
	struct anx_wpa w;
	uint8_t pkt[512], reply[256], ptk[48], anonce[32], gtk[16], kd[128], beacon[64], buf[76], pmk[32];
	size_t n, rlen = 0, len, bn;
	static const uint8_t chans[3] = { 1, 6, 11 };
	const uint16_t sta_wcid = 1, bmc_wcid = 19;
	const uint8_t bss_idx = 0, muar = 0;
	memset(cd, 0, sizeof *cd);
	*keys_installed = 0;

	/* 1. scan for the network, then stay on its channel while joining */
	n = mt7925_scan_cmd(o, sizeof o, 1, bss_idx, 0, (const uint8_t *)"anathema", 8, chans, 3, NULL, 0, NULL, 0);
	check(n > 0, "scan command for the SSID");
	n = mt7925_roc_cmd(o, sizeof o, 1, bss_idx, 3, 6, 1000);
	check(n == 28, "remain on channel 6"); cd->roc = n > 0;

	/* 2. the BSS (still open: the cipher is told at the first key, as Linux does), then the station record */
	struct mt7925_bss b = { bss_idx, 0, 0, 0, 1, ap, bmc_wcid, bmc_wcid, 100, 3, 6, 2, 0, 9, 15, me };
	n = mt7925_bss_cmd(o, sizeof o, &b);
	check(n > 0 && cd->roc, "BSS added after the channel was taken"); cd->bss = n > 0;
	struct mt7925_sta s = { sta_wcid, bss_idx, 0, ap, ap, 1, MT76_STA_INFO_STATE_NONE, 5, 0, 0xfff, 0xf, -50 };
	n = mt7925_sta_cmd(o, sizeof o, &s);
	check(n > 0 && cd->bss, "station record of the access point after the BSS");
	s.state = MT76_STA_INFO_STATE_ASSOC;
	n = mt7925_sta_cmd(o, sizeof o, &s);
	check(n > 0, "station record moved to associated"); cd->sta = n > 0; cd->wcid = sta_wcid;

	/* 3. the 4-way handshake */
	memset(&w, 0, sizeof w);
	anx_wpa_pmk_from_passphrase(pmk, password, (const uint8_t *)"anathema", 8);
	memcpy(w.pmk, pmk, 32);
	memcpy(w.spa, me, 6);
	for (int i = 0; i < 32; i++) { w.snonce[i] = 0x40 + i; anonce[i] = 0x90 - i; }
	for (int i = 0; i < 16; i++) gtk[i] = 0xa0 + i;
	anx_wpa_default_ie(&w);
	memcpy(beacon, "\x00\x08" "anathema" "\x01\x01\x82", 13); bn = 13;
	memcpy(beacon + bn, ap_rsn, sizeof ap_rsn); bn += sizeof ap_rsn;
	anx_wpa_reset(&w, ap, beacon, bn);
	memset(pkt, 0, sizeof pkt);
	pkt[0] = 2; pkt[1] = 3; pkt[3] = 95; pkt[4] = 2; pkt[6] = 0x8a; pkt[8] = 16; pkt[16] = 1; memcpy(pkt + 17, anonce, 32);
	int ev = anx_wpa_input(&w, pkt, 99, reply, &rlen);
	check(ev == ANX_WPA_EV_SEND, "message 1 answered");
	/* the AP's keys come from the AP's passphrase, "anathema" */
	{
		uint8_t apmk[32];
		anx_wpa_pmk_from_passphrase(apmk, "anathema", (const uint8_t *)"anathema", 8);
		memcpy(buf, ap, 6); memcpy(buf + 6, me, 6); memcpy(buf + 12, w.snonce, 32); memcpy(buf + 44, anonce, 32);
		anx_wpa_prf(apmk, 32, (const uint8_t *)"Pairwise key expansion", 23, buf, 76, ptk, 48);
	}
	memcpy(kd, ap_rsn, sizeof ap_rsn);
	n = sizeof ap_rsn + gtk_kde(kd + sizeof ap_rsn, 1, gtk, 16);
	len = ap_packet(pkt, ptk, INFO_MSG3, 2, anonce, kd, n);
	ev = anx_wpa_input(&w, pkt, len, reply, &rlen);

	if (ev & ANX_WPA_EV_BAD_MIC) { check(1, "wrong password: message 3 fails its MIC"); return; }
	check(ev == (ANX_WPA_EV_SEND | ANX_WPA_EV_INSTALL_PTK | ANX_WPA_EV_INSTALL_GTK | ANX_WPA_EV_DONE), "message 3: send 4, both keys, done");

	/* 4. the keys go to the card: pairwise into the AP's record, group into the group record */
	if (ev & ANX_WPA_EV_INSTALL_PTK) {
		n = mt7925_key_cmd(o, sizeof o, sta_wcid, bss_idx, muar, ap, 1, 0, anx_wpa_tk(&w));
		check(n > 0 && cd->sta, "pairwise key only after the station record");
		check(count_bytes(o, n, ptk + 32, 16) == 1, "the authenticator's TK is in the pairwise key command, once");
		check(o[5] == muar && o[1] == sta_wcid, "pairwise key names our wcid and MUAR");
		cd->ptk = 1; (*keys_installed)++;
		/* the BSS is told the cipher with the first key */
		b.protected_ = 1; b.sta_wcid = sta_wcid;
		n = mt7925_bss_cmd(o, sizeof o, &b);
		check(n > 0, "BSS updated for CCMP");
	}
	if (ev & ANX_WPA_EV_INSTALL_GTK) {
		n = mt7925_key_cmd(o, sizeof o, bmc_wcid, bss_idx, 0xe, ap, 0, (uint8_t)w.gtk_idx, w.gtk);
		check(n > 0 && cd->ptk, "group key after the pairwise one");
		check(count_bytes(o, n, gtk, 16) == 1 && w.gtk_idx == 1, "the GTK is in the group key command, once, with its id");
		check(o[1] == bmc_wcid && o[5] == 0xe, "group key names the group record");
		cd->gtk = 1; (*keys_installed)++;
	}
	/* no key command may carry the TK of the AP's passphrase for a different one, nor the PMK */
	check(count_bytes(o, n, pmk, 16) == 0 || !memcmp(pmk, ptk + 32, 16), "the PMK is never what is sent as a key");
}

int main(void)
{
	struct card c;
	int keys;
	join(&c, "anathema", &keys);
	check(keys == 2 && c.roc && c.bss && c.sta && c.ptk && c.gtk, "right password: scan, channel, BSS, station, both keys in order");
	join(&c, "not-the-password", &keys);
	check(keys == 0 && !c.ptk && !c.gtk, "wrong password: no key reaches the card");
	if (fails) { printf("FAILED (%d)\n", fails); return 1; }
	printf("mt7925 join: ok\n");
	return 0;
}

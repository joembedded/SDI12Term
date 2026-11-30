/***********************************************************************************
* File    : SDI12Term.c
*
* SDI12Term - SDI-12 console for Windows
*
* (C)JoEmbedded.de - Version (see below)
*
* Historical build environments:
* - Microsoft Visual Studio Community 2019 Version 16.4.2
* - Embarcadero(R) C++Builder 10.3 (Community Edition)
*
* Versions:
* 1.01 - Detect CRC16 in Replies
* 1.02 - Bug in Scan
* 1.03 - CRC fix
* 1.04 - Bug with negative Values
* 1.05 - Cosmetics
* 1.07 - Added simple logging feature
*
* 1.09 - Repair reply capture, logger bounds and COM port selection.
*
* TODO:
* - Add retries for sensors with slow wake-up.
***********************************************************************************/

#define _CRT_SECURE_NO_WARNINGS // For VisualStudio

#include <conio.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <windows.h>
#include <time.h>
#include <ctype.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <io.h>

#include "com_serial.h"


//---------------------------------------------------------------------------
// Globals
#define VERSION "1.09 / 2026-11-30"
int comnr=1;
/* Serial Port */
SERIAL_PORT_INFO mspi;

#define PROMPT_MS	3000
#define LOOP_MS		10
#define COMMAND_MS	100

#define MAX_CMDLEN	80
unsigned char cmd_buf[MAX_CMDLEN + 1]; // for 0
int cmd_idx = -1;
int cmd_prompt_cnt;

#define REPLY_LEN 80
// The serial thread collects one CR/LF-terminated response after the echoed '!'.
static unsigned char rx_line[REPLY_LEN + 2];
static int rx_len = -1;
static unsigned int rx_count;
static bool rx_complete;
static bool lf_on_break = true;
static LONG verbose = TRUE;

#define LOGFILENAME "logfile.dat"
static char lcmd[256];
static char tmp[256];

/* Console Wrapper EMBARCADERO / VS */
static int loc_kbhit(void) {
#ifdef __BORLANDC__
	return kbhit();
#else // VS
	return _kbhit();
#endif
}
static int loc_getch(void) {
#ifdef __BORLANDC__
	return getch();
#else // VS
	return _getch();
#endif
}

// Both callers supply a 256-byte buffer. Consume an overlong line in full.
static bool read_line(char *line) {
	if (!fgets(line, 256, stdin)) return false;
	size_t length = strcspn(line, "\r\n");
	if (line[length] == 0) {
		int c = getchar();
		if (c != '\n' && c != EOF) {
			while ((c = getchar()) != '\n' && c != EOF) {}
			puts("Input too long (maximum 255 characters).");
			line[0] = 0;
			return false;
		}
	}
	line[length] = 0;
	return true;
}

static bool parse_number(const char *text, int min, int max, int *result) {
	char *end;
	if (!isdigit((unsigned char)*text)) return false;
	errno = 0;
	long value = strtol(text, &end, 10);
	if (errno || *end || value < min || value > max) return false;
	*result = (int)value;
	return true;
}

//---------------------------------------------------------------------------
// Calculate SDI12 CRC16 (using Standard Polynom A001)
static unsigned int calc_sdi12_crc16(const unsigned char* pc, int len) {
	unsigned int crc = 0;
	while (len--) {
		crc ^= *pc++;
		for (int i = 0; i < 8; i++) {
			if (crc & 1) {
				crc >>= 1;
				crc ^= 0xA001;
			}else {
				crc >>= 1;
			}
		}
	}
	return crc;
}

static void check_crc(const unsigned char *line, int length) {
	if (length < 4 || (length != 4 && line[1] != '+' && line[1] != '-')) return;
	const unsigned char *crc = line + length - 3;
	if (crc[0] < 64 || crc[0] > 79 || crc[1] < 64 || crc[1] > 127 ||
		crc[2] < 64 || crc[2] > 127) return;
	unsigned int received = ((crc[0] - 64) << 12) | ((crc[1] - 64) << 6) | (crc[2] - 64);
	printf(received == calc_sdi12_crc16(line, length - 3) ? " => [CRC OK] " : " => [CRC ERROR]\a ");
}

void ext_xl_SerialReaderCallback(unsigned char *bytes, unsigned int count) {
	SerialEnterCritical(&mspi);
	bool show = InterlockedCompareExchange(&verbose, 0, 0) != 0;
	for (unsigned int i = 0; i < count; i++) {
		unsigned char c = bytes[i];
		if (show) {
			if (c >= ' ' && c <= 126) putchar(c);
			else if (!c) printf(lf_on_break ? "\n<BREAK>" : "<BREAK>");
			else if (c == '\r') printf("<CR>");
			else if (c == '\n') printf("<LF>");
			else printf("<%u>", (unsigned)c);
		}
		if (!c) lf_on_break = true;
		else rx_count++;
		if (rx_complete) continue;
		if (rx_len < 0) {
			if (c == '!') rx_len = 0;
		} else if (rx_len == sizeof(rx_line)) {
			rx_len = -1;  // Discard an oversized frame.
		} else {
			rx_line[rx_len++] = c;
			if (c == '\n' && rx_len >= 2 && rx_line[rx_len - 2] == '\r') {
				rx_len -= 2;
				rx_line[rx_len] = 0;
				rx_complete = true;
				check_crc(rx_line, rx_len);
			}
		}
	}
	SerialLeaveCritical(&mspi);
}

#define BREAK_MS 20
#define AFTER_BREAK_MS 10

// Return the number of non-break bytes (including the local command echo).
static int sdi_sendcmd(unsigned char *cmd, char *reply) {
	int length = (int)strlen((char *)cmd);
	if (reply) reply[0] = 0;
	SerialEnterCritical(&mspi);
	rx_count = 0;
	rx_len = -1;
	rx_complete = false;
	lf_on_break = false;
	SerialLeaveCritical(&mspi);

	if (!SerialSetCommBreak(&mspi)) return -1;
	Sleep(BREAK_MS);
	if (!SerialClearCommBreak(&mspi)) return -1;
	Sleep(AFTER_BREAK_MS);
	if (SerialWriteCommBlock(&mspi, cmd, length) != length) return -1;

	unsigned int previous = 0;
	ULONGLONG start = GetTickCount64();
	for (;;) {
		Sleep(COMMAND_MS);
		SerialEnterCritical(&mspi);
		unsigned int current = rx_count;
		if (current == previous || GetTickCount64() - start >= 3000) {
			if (reply && rx_complete) memcpy(reply, rx_line, rx_len + 1);
			SerialLeaveCritical(&mspi);
			return (int)current;
		}
		previous = current;
		SerialLeaveCritical(&mspi);
	}
}

// Scan the Bus
static void sdi_scanbus(unsigned char astart, unsigned char aend) {
	printf("\n--- Scan Start ---\n");
	for (unsigned char ai = astart; ai <= aend; ai++) {
		sprintf((char*) cmd_buf, "%cI!", ai);
		cmd_idx = 3;
		printf("Scan %c => ",ai);
		cmd_prompt_cnt = 0;	// Editing finished
		int reply_cnt = sdi_sendcmd(cmd_buf, NULL);
		if (reply_cnt == cmd_idx) printf(" => <NO_REPLY>"); // Count each readback char
		else if (reply_cnt < cmd_idx) printf(" => <SDI_ERROR>\a"); // Nothing read???
		printf("\n");
		cmd_idx = -1;
	}
	printf("\n");
}

// Validate the entire sequence before transmitting or creating a log file.
static bool valid_sequence(const char *seq) {
	bool has_command = false;
	while (*seq) {
		seq += strspn(seq, " ");
		size_t n = strcspn(seq, " ");
		if (!n) break;
		if (n > MAX_CMDLEN) return false;
		if (*seq == '*') {
			char delay[MAX_CMDLEN + 1];
			int seconds;
			memcpy(delay, seq + 1, n - 1);
			delay[n - 1] = 0;
			if (!parse_number(delay, 0, 60, &seconds)) return false;
		} else {
			if (seq[n - 1] != '!' || memchr(seq, '!', n - 1)) return false;
			has_command = true;
		}
		seq += n;
	}
	return has_command;
}

static void run_logger(int period) {
	printf("Optional log header (press Enter to skip): ");
	if (!read_line(tmp)) return;
	FILE *file = fopen(LOGFILENAME, "a");
	if (!file) { perror(LOGFILENAME); return; }
	time_t now = time(NULL);
	char stamp[32];
	strftime(stamp, sizeof(stamp), "%d %m %Y %H:%M", localtime(&now));
	fprintf(file, "# Date:%s, Cmd:'%s' Period(sec):%d\n", stamp, lcmd, period);
	if (*tmp) fprintf(file, "# Comment: %s\n", tmp);
	if (fclose(file) != 0) { perror(LOGFILENAME); return; }

	puts("Logger running. Press Esc to stop.");
	ULONGLONG due = GetTickCount64();
	for (unsigned int row = 0;; row++) {
		while (GetTickCount64() < due) {
			if (loc_kbhit() && loc_getch() == 27) return;
			Sleep(50);
		}
		if (loc_kbhit() && loc_getch() == 27) return;
		due = GetTickCount64() + (ULONGLONG)period * 1000;
		// At most one token per two input bytes, each contributing one reply and a space.
		char logline[(sizeof(lcmd) / 2 + 1) * (REPLY_LEN + 1) + 16];
		int used = sprintf(logline, "%u", row);
		for (const char *pc = lcmd; *pc;) {
			pc += strspn(pc, " ");
			size_t n = strcspn(pc, " ");
			if (!n) break;
			memcpy(cmd_buf, pc, n);
			cmd_buf[n] = 0;
			pc += n;
			if (cmd_buf[0] == '*') {
				ULONGLONG until = GetTickCount64() + 1000ULL * atoi((char *)cmd_buf + 1);
				while (GetTickCount64() < until) {
					if (loc_kbhit() && loc_getch() == 27) return;
					Sleep(50);
				}
			} else {
				char reply[REPLY_LEN + 1];
				int received = sdi_sendcmd(cmd_buf, reply);
				printf("%s => %s\n", cmd_buf, *reply ? reply :
					(received < (int)n ? "<SDI_ERROR>" : "<NO_REPLY>"));
				used += sprintf(logline + used, " %s", reply);
			}
		}
		puts(logline);
		file = fopen(LOGFILENAME, "a");
		if (!file) { perror(LOGFILENAME); return; }
		int written = fprintf(file, "%s\n", logline);
		if (fclose(file) != 0 || written < 0) { perror(LOGFILENAME); return; }
	}
}

/*--- sdi_term()) ------*/
static void sdi_term(void){
	int c,cc;
	int per;

	printf("\n--- Menu ---\n");
	printf("Enter SDI12 Commands, send it with '!' (leading <BREAK> added).\n");
	printf("Non-SDI12 characters in Commands (<NL>,<CR>, ...) are ignored.\n");
	printf("<TAB><s>: Scan SDI12 Bus (Addresses '0' to '9')\n");
	printf("<TAB><l>: Start Logger\n");
	printf("<ESC>: Exit\n\n");

	printf("Ready...\n");
	for(;;){

		if (loc_kbhit()) {
			c = loc_getch();
			if (c == 27) {
				printf("<ESC>");
				break;	// ESC -> Exit
			} if (c == '\t') {
				if (cmd_prompt_cnt > 0) {
					printf(" => <INPUT CANCELED>\a");	// Ignore this command
					cmd_idx = -1;
					cmd_prompt_cnt = 0;
				}
				printf("\n--- Tab menu ---\n");
				printf("<s>: Scan SDI12 Bus (Addresses '0' to '9')\n");
				printf("<l>: Start Logger (File: '%s')\n", LOGFILENAME);
				printf("Other: Exit\n\n");
				for (;;) {
					if (!loc_kbhit()) {
						Sleep(LOOP_MS);
						continue;
					}
					cc = loc_getch();
					if (tolower(cc) == 's') {
						sdi_scanbus('0', '9');
						break;
					}
					if (tolower(cc) == 'l') {
						printf("Logger:\n");
						FILE* tf = fopen(LOGFILENAME, "r");
						if(tf){
							fclose(tf);
							printf("Delete existing logfile '%s'? y/(n):", LOGFILENAME);
							if (!read_line(tmp)) break;
							if (tolower((unsigned char)tmp[0]) == 'y') {
								if (remove(LOGFILENAME) != 0) { perror(LOGFILENAME); break; }
							}
						}
						if (strlen(lcmd)) {
							printf("Enter new Logger-Cmd-List? (Existing: '%s')? y/(n):", lcmd);
							if (!read_line(tmp)) break;
							if (tolower((unsigned char)tmp[0]) == 'y') {
								*lcmd = 0;
							}
						}
						if (!strlen(lcmd)) {
							puts("Enter commands separated by spaces. Use *N to wait N seconds.");
							printf("Command list [0M! *1 0D0!]: ");
							if (!read_line(lcmd)) break;
							if (strlen(lcmd) <= 0) strcpy(lcmd, "0M! *1 0D0!");
						}
						if (!valid_sequence(lcmd)) {
							puts("Use space-separated commands ending in ! (up to 80 characters) or *0 to *60.");
							*lcmd = 0;
							break;
						}
						printf("Period (in sec, >= 5): ");
						if (!read_line(tmp)) break;
						if (!parse_number(tmp, 5, INT_MAX, &per)) { puts("Invalid period."); break; }
						InterlockedExchange(&verbose, FALSE);
						run_logger(per);
						InterlockedExchange(&verbose, TRUE);

						break;
					}
					else break;
				}
				printf("Done, Ready...\n");

			}else if (c == '\b') {	// Backspace
				if (cmd_idx > 0) {
					cmd_prompt_cnt = PROMPT_MS;
					printf("\b \b");
					cmd_buf[--cmd_idx] = 0;
				}else if(!cmd_idx) {
					cmd_prompt_cnt = PROMPT_MS;
					printf("\b\b\b   \b\b\b");
					cmd_idx = -1;
					cmd_prompt_cnt = 0;
				}
			}else if (c >= ' ' && c <= 126 && cmd_idx < MAX_CMDLEN) {
				cmd_prompt_cnt = PROMPT_MS;
				if (cmd_idx < 0) {
					printf("\n> ");
					cmd_idx = 0;
				}

				printf("%c",c);
				cmd_buf[cmd_idx++] = (unsigned char)c;
				cmd_buf[cmd_idx] = 0;
				if (c == '!') {	// Send CMD after '!'
					printf(" => ");
					cmd_prompt_cnt = 0;	// Editing finished
					int reply_cnt = sdi_sendcmd(cmd_buf, NULL);
					if (reply_cnt == cmd_idx) printf(" => <NO_REPLY>\a"); // Count each readback char
					else if (reply_cnt < cmd_idx) printf(" => <SDI_ERROR>\a"); // Nothing read???
					cmd_idx = -1;
				}
			}else if (c == '\r' || c == '\n') {	// NL/CR
				if (cmd_prompt_cnt > 0) {
					printf(" => <INPUT CANCELED>\a\n");	// Ignore this command
					cmd_idx = -1;
					cmd_prompt_cnt = 0;	// Editing finished
				}else {
					printf("\n"); // NL for cosmetics
				}
			}else { // ignore Non-CMD Characters NL, CR, ...
				printf("\a");
			}
		}

		Sleep(LOOP_MS);
		if (cmd_prompt_cnt > 0) {
			cmd_prompt_cnt -= LOOP_MS;
			if (cmd_prompt_cnt <= 0) {
				printf(" => <INPUT TIMEOUT>\a");	// Ignore this command
				cmd_idx = -1;
			}
		}
	}
	while(loc_kbhit()) (void)loc_getch();
}

static void usage(void) {
	puts("Usage: SDI12Term.exe [-cN]\n"
		 "N is the Windows COM port number (1-255, default 1). Serial format: 1200 baud, 7E1.\n"
		 "Example: SDI12Term.exe -c3");
}

int main(int argc, char *argv[]) {
	printf("SDI12Term V" VERSION " (C) JoEmbedded.de\n");
	if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h") || !strcmp(argv[1], "/?"))) {
		usage();
		return EXIT_SUCCESS;
	}
	if (argc > 1 && (argc != 2 || strncmp(argv[1], "-c", 2) ||
		!parse_number(argv[1] + 2, 1, 255, &comnr))) {
		usage();
		return EXIT_FAILURE;
	}

	for (;;) {
		printf("Opening COM%d...\n", comnr);
		mspi.com_nr = comnr;
		mspi.baudrate = 1200;
		if (SerialOpen(&mspi) == 0) break;
		printf("Could not open or configure COM%d. Detected ports:", comnr);
		for (int i = 1; i <= 255; i++) {
			char name[16], target[512];
			sprintf(name, "COM%d", i);
			if (QueryDosDeviceA(name, target, sizeof(target))) printf(" %s", name);
		}
		puts("");
		if (argc != 1 || !_isatty(_fileno(stdin))) return EXIT_FAILURE;
		printf("Enter a COM port number, or press Enter to quit: ");
		if (!read_line(tmp) || !parse_number(tmp, 1, 255, &comnr)) return EXIT_FAILURE;
	}

	int status = EXIT_SUCCESS;
	if (!SerialSetParityDataStop(&mspi, EVENPARITY, 7, ONESTOPBIT)) {
		fprintf(stderr, "COM%d does not support 1200 baud, 7E1.\n", comnr);
		status = EXIT_FAILURE;
	} else {
		sdi_term();
	}
	SerialClose(&mspi);
	return status;
}

/***********************************************************************************
* File    : com_serial.c
*
* Windows COM port driver for SDI12Term
*
* (C)JoEmbedded.de
*
* Historical build environments:
* - Microsoft Visual Studio Community 2019 Version 16.4.2
* - Embarcadero(R) C++Builder 10.3 (Community Edition)
*
***********************************************************************************/

#define _CRT_SECURE_NO_WARNINGS // For VisualStudio

#include <windows.h>
#include <winioctl.h>
#include <string.h>
#include <stdio.h>

#include "com_serial.h"

#define MAX_SIZE (4096 + 100)

static DWORD WINAPI SerialCommReader(void *data) {
	SERIAL_PORT_INFO *spi = data;
	unsigned char buffer[MAX_SIZE];
	for (;;) {
		// Serialize starting a wait with shutdown so cancellation cannot miss it.
		SerialEnterCritical(spi);
		int waiting = !spi->closing && SerialWaitCommEvent(spi);
		SerialLeaveCritical(spi);
		if (!waiting || !(SerialCheckForCommEvent(spi, TRUE) & EV_RXCHAR)) break;
		int count;
		do {
			count = SerialReadCommBlock(spi, (char *)buffer, sizeof(buffer), FALSE);
			if (count > 0) {
#ifdef COM_CB_XL
				ext_xl_SerialReaderCallback(buffer, count);
#else
				for (int i = 0; i < count; i++) ext_SerialReaderCallback(buffer[i]);
#endif
			}
		} while (count == sizeof(buffer));
	}
	return 0;
}

int SerialTest(int com_nr){
	HANDLE hPortHandle;
	char buf[24];

	sprintf(buf,"\\\\.\\COM%d",com_nr);	// Use the device path for ports above COM9.
	hPortHandle = CreateFileA(buf, GENERIC_READ | GENERIC_WRITE,
				 0, NULL, OPEN_EXISTING,
				 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH |
				 FILE_FLAG_OVERLAPPED , NULL);

	if(hPortHandle == INVALID_HANDLE_VALUE) {
		return -1; // Not Available
	}else{
		 CloseHandle(hPortHandle);
		 return 0;
	}
}


static void release_handles(SERIAL_PORT_INFO *spi) {
	if (spi->olRead.hEvent) CloseHandle(spi->olRead.hEvent);
	if (spi->olWrite.hEvent) CloseHandle(spi->olWrite.hEvent);
	if (spi->olWait.hEvent) CloseHandle(spi->olWait.hEvent);
	CloseHandle(spi->hPortId);
	spi->hPortId = INVALID_HANDLE_VALUE;
}

// Returns zero on success. Release partial initialization before allowing a retry.
int SerialOpen(SERIAL_PORT_INFO *spi) {
	char path[24];
	sprintf(path, "\\\\.\\COM%d", spi->com_nr);
	spi->hPortId = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
	if (spi->hPortId == INVALID_HANDLE_VALUE) return -1;
	spi->closing = FALSE;
	ZeroMemory(&spi->olRead, sizeof(spi->olRead));
	ZeroMemory(&spi->olWrite, sizeof(spi->olWrite));
	ZeroMemory(&spi->olWait, sizeof(spi->olWait));
	spi->olRead.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
	spi->olWrite.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
	spi->olWait.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
	int result = -2;
	if (!spi->olRead.hEvent || !spi->olWrite.hEvent || !spi->olWait.hEvent) goto fail;

	result = -4;
	if (!spi->baudrate) spi->baudrate = DEFAULT_BAUDRATE;
	if (!SerialSetBaudRate(spi, spi->baudrate) ||
		!SerialSetParityDataStop(spi, NOPARITY, 8, ONESTOPBIT) ||
		!SerialSetFlowControl(spi, spi->flags & 1) ||
		!SerialSetReadTimeouts(spi, MAXDWORD, 0, 0) ||
		!SerialSetWriteTimeouts(spi, 0, 3000) ||
		!SerialSetCommMask(spi, EV_RXCHAR)) goto fail;

	SerialSetBufferSizes(spi, MAX_SIZE, MAX_SIZE);
	SerialPurgeCommAll(spi);
	SerialEscapeCommFunction(spi, SETDTR);
	SerialEscapeCommFunction(spi, SETRTS);
	result = -5;
	if (!InitializeCriticalSectionAndSpinCount(&spi->ComCritical, 1)) goto fail;
	if (!SerialStartCommThread(spi, SerialCommReader, spi)) {
		DeleteCriticalSection(&spi->ComCritical);
		result = -3;
		goto fail;
	}
	return 0;

fail:
	release_handles(spi);
	return result;
}

void SerialClose(SERIAL_PORT_INFO *spi) {
	SerialStopCommThread(spi);
	SerialEscapeCommFunction(spi, CLRDTR);
	SerialEscapeCommFunction(spi, CLRRTS);
	SerialPurgeCommAll(spi);
	release_handles(spi);
	DeleteCriticalSection(&spi->ComCritical);
}

void SerialEnterCritical(SERIAL_PORT_INFO* spi){
	EnterCriticalSection(&spi->ComCritical);
}
void SerialLeaveCritical(SERIAL_PORT_INFO* spi){
	LeaveCriticalSection(&spi->ComCritical);
}

// Set the line rate while preserving the other DCB settings.
int SerialSetBaudRate(SERIAL_PORT_INFO* spi,int nBaudRate){
	 DCB dcb;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;
	 // Always retrieve the current state before modifying it
	 dcb.DCBlength = sizeof(DCB);
	 bRetVal = GetCommState(spi->hPortId, &dcb);
	 if(bRetVal){
		 dcb.BaudRate = nBaudRate;
		 bRetVal = SetCommState(spi->hPortId, &dcb);
	 }
	 if(!bRetVal) spi->dwLastError = GetLastError();
	 return bRetVal;
}

int SerialSetParityDataStop(SERIAL_PORT_INFO* spi, int nParity, int nDataBits, int nStopBits){
	 DCB dcb;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;
	 dcb.DCBlength = sizeof(DCB);
	 bRetVal = GetCommState(spi->hPortId, &dcb);

	 if(bRetVal)
	 {
		 dcb.Parity   = (unsigned char)nParity;
		 dcb.ByteSize = (unsigned char)nDataBits;
		 dcb.StopBits = (unsigned char)nStopBits;
		 dcb.fParity  = TRUE;        // Parity errors are reported
		 dcb.fErrorChar = FALSE;

		 // Enable the options
		 bRetVal = SetCommState(spi->hPortId, &dcb);
	 }

	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

/* Type of RTS Flow Control
* BUG: support.microsoft says, that there is a BUG in the RTS_CONTROL-TOGGLE
* implementation. So we can't use it... */
int SerialSetFlowControl(SERIAL_PORT_INFO* spi,int nFlowCtrl){
	 DCB  dcb;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;

	 dcb.DCBlength = sizeof(DCB);
	 bRetVal = GetCommState(spi->hPortId, &dcb);

	 if(bRetVal){
		 // Set hardware flow control options
		 switch(nFlowCtrl){
		 case RTS_HANDSHAKE_OFF:	// No Handshake at all
			dcb.fOutxCtsFlow = FALSE;
			// Note: If trying to access a device which usese handshake with RTS_HANDSHAKE_OFF,
         // the device will not respond with RTS_CONTROL_DISABLE...
			//dcb.fRtsControl = RTS_CONTROL_DISABLE; // Initial State: RTS is OFF
			dcb.fRtsControl = RTS_CONTROL_ENABLE; // Initial State: RTS is ON
			break;
		 case RTS_CTS_HANDSHAKE:	// Standard RTS-CTS
			dcb.fOutxCtsFlow = TRUE;
			dcb.fRtsControl = RTS_CONTROL_HANDSHAKE;
			break;
		 default:
			return 0;
		 }
	 }
	 if(bRetVal){
		 // Enable DTR-Signal, but don't use it..
		 dcb.fOutxDsrFlow = 0;
		 dcb.fDtrControl = DTR_CONTROL_ENABLE; // DTR for our Purpose always on...
		 dcb.fDsrSensitivity=FALSE;

		 // Disable software flow control options
		 dcb.fInX = dcb.fOutX = 0;
		 dcb.fTXContinueOnXoff = TRUE;
		 // Miscellaneous
		 dcb.fBinary = TRUE;     // Must always be TRUE for NT
		 dcb.fNull = FALSE;      // Keep received null bytes

		 // Enable the options
		 bRetVal = SetCommState(spi->hPortId, &dcb);
	 }

	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

int SerialSetBufferSizes(SERIAL_PORT_INFO* spi,int nInBufSize, int nOutBufSize){
	int bRetVal;
	spi->dwLastError = ERROR_SUCCESS;

	bRetVal = SetupComm(spi->hPortId, nInBufSize, nOutBufSize);
	if(!bRetVal)spi-> dwLastError = GetLastError();

	return bRetVal;
}

int SerialSetReadTimeouts(SERIAL_PORT_INFO* spi,int nInterval, int nMultiplier,  int nConstant){
	 COMMTIMEOUTS  CommTimeouts;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;

	 // Set the read timeout values
	 bRetVal = GetCommTimeouts(spi->hPortId, &CommTimeouts);
	 if(bRetVal){
		 CommTimeouts.ReadIntervalTimeout = nInterval;
		 CommTimeouts.ReadTotalTimeoutMultiplier = nMultiplier;
		 CommTimeouts.ReadTotalTimeoutConstant = nConstant;
		 bRetVal = SetCommTimeouts(spi->hPortId, &CommTimeouts);
	 }

	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

int SerialSetWriteTimeouts(SERIAL_PORT_INFO* spi,int nMultiplier, int nConstant)
{
	 COMMTIMEOUTS  CommTimeouts;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;

	 // Set the write timeout values
	 bRetVal = GetCommTimeouts(spi->hPortId, &CommTimeouts);
	 if(bRetVal){
		 CommTimeouts.WriteTotalTimeoutMultiplier = nMultiplier;
		 CommTimeouts.WriteTotalTimeoutConstant = nConstant;
		 bRetVal = SetCommTimeouts(spi->hPortId, &CommTimeouts);
	 }

	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

int SerialStartCommThread(SERIAL_PORT_INFO* spi,LPTHREAD_START_ROUTINE CommProc, void *pvData){
	 if(spi->hThread){
		 // A thread is already active for this object
		 spi->dwLastError = ERROR_ALREADY_EXISTS;
		 return FALSE;
	 }

	 spi->dwLastError = ERROR_SUCCESS;

	 // Create a separate thread to send and/or receive data
	 spi->hThread = CreateThread(NULL, 0, CommProc, pvData, 0, &spi->dwThreadId);
	 if(!spi->hThread) return FALSE;
	 return TRUE;
}

DWORD SerialStopCommThread(SERIAL_PORT_INFO *spi) {
	DWORD exit_code = 0;
	if (!spi->hThread) return exit_code;
	SerialEnterCritical(spi);
	spi->closing = TRUE;
	SetCommMask(spi->hPortId, 0);
	CancelIoEx(spi->hPortId, NULL);
	SerialLeaveCritical(spi);
	WaitForSingleObject(spi->hThread, INFINITE);
	GetExitCodeThread(spi->hThread, &exit_code);
	CloseHandle(spi->hThread);
	spi->hThread = NULL;
	spi->dwThreadId = 0;
	return exit_code;
}

int SerialReadCommBlock(SERIAL_PORT_INFO *spi, LPSTR bytes, int length, int exact) {
	DWORD count = 0;
	COMSTAT state;
	DWORD errors;
	if (!ClearCommError(spi->hPortId, &errors, &state)) return 0;
	spi->dwCommErrors = errors;
	if (!exact && (DWORD)length > state.cbInQue) length = (int)state.cbInQue;
	if (length <= 0) return 0;
	if (!ReadFile(spi->hPortId, bytes, length, &count, &spi->olRead)) {
		if (GetLastError() != ERROR_IO_PENDING ||
			!GetOverlappedResult(spi->hPortId, &spi->olRead, &count, TRUE)) return 0;
	}
	return (int)count;
}

int SerialWriteCommBlock(SERIAL_PORT_INFO *spi, unsigned char *bytes, int length) {
	DWORD count = 0;
	if (!WriteFile(spi->hPortId, bytes, length, &count, &spi->olWrite)) {
		if (GetLastError() != ERROR_IO_PENDING ||
			!GetOverlappedResult(spi->hPortId, &spi->olWrite, &count, TRUE)) return 0;
	}
	return (int)count;
}

int SerialWaitCommEvent(SERIAL_PORT_INFO *spi) {
	spi->dwEventMask = 0;
	return WaitCommEvent(spi->hPortId, &spi->dwEventMask, &spi->olWait) ||
		GetLastError() == ERROR_IO_PENDING;
}

DWORD SerialCheckForCommEvent(SERIAL_PORT_INFO *spi, int wait) {
	DWORD unused;
	if (!GetOverlappedResult(spi->hPortId, &spi->olWait, &unused, wait)) return 0;
	return spi->dwEventMask;
}

int SerialSetCommBreak(SERIAL_PORT_INFO* spi){
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;

	 bRetVal = SetCommBreak(spi->hPortId);
	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}


int SerialClearCommBreak(SERIAL_PORT_INFO* spi){
	int bRetVal;

	spi->dwLastError = ERROR_SUCCESS;

	 bRetVal = ClearCommBreak(spi->hPortId);
	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

int SerialEscapeCommFunction(SERIAL_PORT_INFO* spi,int dwFunc){
	 DCB  dcb;
	 int bRetVal;

	 spi->dwLastError = ERROR_SUCCESS;

	 dcb.DCBlength = sizeof(DCB);
	 if (!GetCommState(spi->hPortId, &dcb)) return FALSE;

	 // The EscapeComm() function should not be used to adjust line
	 // settings if dcb.fDtrControl is set to DTR_CONTROL_HANDSHAKE
	 // or dcb.fRtsControl is set to RTS_CONTROL_HANDSHAKE or
	 // RTS_CONTROL_TOGGLE (that's what is says in the online help
	 // for the DCB structure).
	 if((dcb.fDtrControl == DTR_CONTROL_HANDSHAKE) &&  (dwFunc == CLRDTR || dwFunc == SETDTR)) return FALSE;

	 if((dcb.fRtsControl == RTS_CONTROL_HANDSHAKE || dcb.fRtsControl == RTS_CONTROL_TOGGLE) &&   (dwFunc == CLRRTS || dwFunc == SETRTS))	 return FALSE;

	 bRetVal = EscapeCommFunction(spi->hPortId, dwFunc);
	 if(!bRetVal) spi->dwLastError = GetLastError();
	 return bRetVal;
}

int SerialGetCommModemStatus(SERIAL_PORT_INFO* spi,LPDWORD lpModemStat){
	 int bRetVal;
	 spi->dwLastError = ERROR_SUCCESS;

	 bRetVal = GetCommModemStatus(spi->hPortId, lpModemStat); // OK: <>0 Error: 0
	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

// NOTE: MSKB Article ID: Q137862 - Unless it has been fixed, a bug in
//       Win95 prevents EV_RING from being seen.
int SerialSetCommMask(SERIAL_PORT_INFO* spi,DWORD fdwEvtMask){
	 int bRetVal;
	 spi->dwLastError = ERROR_SUCCESS;

	 bRetVal = SetCommMask(spi->hPortId, fdwEvtMask);
	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}

// Simply Purge ALL...
int SerialPurgeCommAll(SERIAL_PORT_INFO* spi){
	 int bRetVal;
	 spi->dwLastError = ERROR_SUCCESS;
	 bRetVal = 	PurgeComm(spi->hPortId, PURGE_TXABORT | PURGE_RXABORT |	 PURGE_TXCLEAR | PURGE_RXCLEAR);
	 if(!bRetVal) spi->dwLastError = GetLastError();

	 return bRetVal;
}
// END

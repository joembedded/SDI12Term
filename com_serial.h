/***********************************************************************************
* File    : com_serial.h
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


#pragma once

#ifdef __cplusplus
extern "C"{
#endif

// Parameters
#define COM_CB_XL       // If defined use "Block"-Callback, new since 3/18
#define DEFAULT_BAUDRATE 	115200

#define RTS_HANDSHAKE_OFF 0 // Default
#define RTS_CTS_HANDSHAKE 1 // For Modems, etc..
#define S_SETDTR        1
#define S_CLRDTR        0

// Zero-initialize before the first call to SerialOpen.
typedef struct serial_port_info {
	int com_nr;
	int baudrate;
	int flags;                 // Bit 0 enables RTS/CTS flow control.
	HANDLE hPortId;
	HANDLE hThread;
	DWORD dwThreadId;
	DWORD dwLastError;
	DWORD dwCommErrors;
	DWORD dwEventMask;
	BOOL closing;              // Protected by ComCritical.
	OVERLAPPED olWait, olRead, olWrite;
	CRITICAL_SECTION ComCritical;
} SERIAL_PORT_INFO;

extern int SerialTest(int com_nr);
extern  int SerialOpen(SERIAL_PORT_INFO* spi);
extern  void SerialClose(SERIAL_PORT_INFO* spi);
extern  int SerialEscapeCommFunction(SERIAL_PORT_INFO* spi ,int dwFunc);

extern void SerialEnterCritical(SERIAL_PORT_INFO* spi);
extern void SerialLeaveCritical(SERIAL_PORT_INFO* spi);

#ifdef COM_CB_XL
 extern  void ext_xl_SerialReaderCallback(unsigned char *pc, unsigned int anz);
#else
 extern  void ext_SerialReaderCallback(unsigned char c);
#endif
extern  int SerialWriteCommBlock(SERIAL_PORT_INFO* spi,unsigned char* lpBytes, int nBytesToWrite);


// Serial port configuration and I/O
extern  int SerialSetCommBreak(SERIAL_PORT_INFO* spi);
extern  int SerialClearCommBreak(SERIAL_PORT_INFO* spi);
extern  int SerialSetBaudRate(SERIAL_PORT_INFO* spi,int nBaudRate);
extern  int SerialSetParityDataStop(SERIAL_PORT_INFO* spi, int nParity, int nDataBits, int nStopBits);
extern  int SerialSetFlowControl(SERIAL_PORT_INFO* spi,int nFlowCtrl);
extern  int SerialSetBufferSizes(SERIAL_PORT_INFO* spi,int nInBufSize, int nOutBufSize);
extern  int SerialSetReadTimeouts(SERIAL_PORT_INFO* spi,int nInterval, int nMultiplier,  int nConstant);
extern  int SerialSetWriteTimeouts(SERIAL_PORT_INFO* spi,int nMultiplier, int nConstant);
extern  int SerialStartCommThread(SERIAL_PORT_INFO* spi,LPTHREAD_START_ROUTINE CommProc, void *pvData);
extern  DWORD SerialStopCommThread(SERIAL_PORT_INFO* spi);
extern  int SerialReadCommBlock(SERIAL_PORT_INFO* spi,LPSTR lpBytes, int nBytesToRead,	 int bExactSize);
extern  int SerialWaitCommEvent(SERIAL_PORT_INFO* spi);
extern  DWORD SerialCheckForCommEvent(SERIAL_PORT_INFO* spi,int bWait);
extern  int SerialGetCommModemStatus(SERIAL_PORT_INFO* spi,LPDWORD lpModemStat);
extern  int SerialSetCommMask(SERIAL_PORT_INFO* spi,DWORD fdwEvtMask);
extern  int SerialPurgeCommAll(SERIAL_PORT_INFO* spi);

#ifdef __cplusplus
}
#endif


// END

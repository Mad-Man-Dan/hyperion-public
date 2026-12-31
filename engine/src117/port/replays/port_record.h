// port_record.h -- --record: a game played for so many frames, then its replay kept
// (port_record.cpp).
#ifndef PORT_RECORD_H
#define PORT_RECORD_H

// --record (port_record.cpp): after each frame of a game, whether it is time to leave it;
// after the game, its replay copied where asked and the program ended.
void PortRecordFrame(void);
void PortRecordAfterGame(void);

// The crash report (port_crash.cpp): in a game being recorded, its replay up to the frame the
// program stopped at, written as CrashReplay.rep beside LastReplay.rep, its path in pszPath;
// false, and nothing written, when no game is recording.
bool PortRecordCrashReplay(char *pszPath, unsigned cchPath);

#endif

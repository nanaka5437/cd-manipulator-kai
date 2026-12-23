#pragma once
#include <atomic>
#include "logwindow.h"
#include "cdwriter.h"
#include "DirStructure.h"
#include "SubcodeGeneratorMS.h"
#include "CDController.h"

class CWriteThread
{
public:
	CWriteThread(void);
	~CWriteThread(void);
	CLogWindow *m_LogWnd;
	CCDController *m_CD;
	CString m_CueFileName;
	CWnd *m_ParentWnd;
	CDirStructure *m_Dir;
	CListCtrl *m_List;
	CString m_VolumeLabel;
	DWORD m_TotalFrames;
protected:
	HANDLE m_hThread;
	DWORD m_ThreadID;
	bool m_ModeMS;
	bool m_UserDataOnly;	//   the image has 2048 bytes per sector
	bool PrepareIsoFile(CString &CueSheet,DWORD &ImageSize);
public:
	static bool DetectIsoFormat(const BYTE *Header,ULONGLONG FileSize,CString &CueSheet,DWORD &ImageSize,bool &UserDataOnly);
	std::atomic<bool> m_StopFlag{false};
	void StartThread(void);
	void StopThread(void);
	DWORD ThreadFunction(void);
	DWORD WriteImage(void);
	DWORD WriteImageSubSS(void);
	DWORD WriteImageSubMS(void);
	bool m_Success;
	DWORD Mastering(void);
	bool CreateCueSheet(CString &CueSheet);
	void ReportSourceReadError(LPCSTR FileName);
	DWORD MasteringSub(void);
	int DetectCommand(void);
	void LogWriteErrorStatus(void);
	CSubcodeGeneratorMS m_SubMS;
};

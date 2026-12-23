#include "StdAfx.h"
#include "createthread.h"
#include "CreateProgressDialog.h"
#include "CDType.h"
#include "Setting.h"
#include "CheckSector.h"

//   Thread function for CReadThread
static DWORD WINAPI CreateIsoThread(LPVOID Thread)
{
	DWORD RetValue;

	RetValue = ((CCreateThread*)Thread)->ThreadFunction();


	ExitThread(RetValue);
	return RetValue;
}

static bool GetFileIdentity(LPCSTR FileName,BY_HANDLE_FILE_INFORMATION &Info)
{
	HANDLE hFile;
	BOOL Result;

	hFile = CreateFile(FileName,0,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
	if(hFile == INVALID_HANDLE_VALUE){
		return false;
	}
	Result = GetFileInformationByHandle(hFile,&Info);
	CloseHandle(hFile);
	return Result != FALSE;
}

static bool IsSameFile(const BY_HANDLE_FILE_INFORMATION &Info,LPCSTR FileName)
{
	BY_HANDLE_FILE_INFORMATION Other;

	return GetFileIdentity(FileName,Other) &&
		Info.dwVolumeSerialNumber == Other.dwVolumeSerialNumber &&
		Info.nFileIndexHigh == Other.nFileIndexHigh &&
		Info.nFileIndexLow == Other.nFileIndexLow;
}

static bool ContainsFile(CDirStructure *Dir,const BY_HANDLE_FILE_INFORMATION &Info)
{
	CDirStructure *p;

	for(p = Dir->GetFile();p != NULL;p = p->GetNext()){
		if(IsSameFile(Info,p->m_RealFileName)){
			return true;
		}
	}
	for(p = Dir->GetDirectory();p != NULL;p = p->GetNext()){
		if(ContainsFile(p,Info)){
			return true;
		}
	}
	return false;
}

CCreateThread::CCreateThread(void)
{
	m_LogWnd = NULL;
	m_TrackList = NULL;
	m_Dir = NULL;
	m_ParentWnd = NULL;

	m_hThread = NULL;
	m_ThreadID = 0;
	m_StopFlag = false;
}

CCreateThread::~CCreateThread(void)
{
	StopThread();
}

void CCreateThread::StartThread(void)
{
	StopThread();
	m_StopFlag = false;
	m_hThread = CreateThread(NULL,0,CreateIsoThread,this,0,&m_ThreadID);
	if(m_hThread == NULL){
		return;
	}
	SetThreadPriority(m_hThread,THREAD_PRIORITY_IDLE);
}

void CCreateThread::StopThread(void)
{
	if(m_hThread == NULL){
		return;
	}

	m_StopFlag = true;
	DWORD waitRes;
	while((waitRes = MsgWaitForMultipleObjects(1, &m_hThread, FALSE, 100, QS_ALLINPUT)) != WAIT_OBJECT_0){
		if(waitRes == WAIT_OBJECT_0 + 1){
			MSG msg;
			while(PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)){
				if(msg.message == WM_QUIT){
					PostQuitMessage((int)msg.wParam);
					WaitForSingleObject(m_hThread, INFINITE);
					goto thread_done;
				}
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		} else if(waitRes == WAIT_FAILED){
			break;
		}
	}
thread_done:
	CloseHandle(m_hThread);
	m_hThread = NULL;
}

DWORD CCreateThread::ThreadFunction(void)
{
	CCreateProgressDialog *dlg = (CCreateProgressDialog*)m_ParentWnd;
	bool RetValue;

	CreateFileName();
	RetValue = CreateIso();

	m_Success = false;
	if(!m_StopFlag){
		if(RetValue){
			dlg->m_Message = MSG(62);
			m_LogWnd->AddMessage(LOG_INFO,MSG(62));
			m_Success = true;
		}
		PostMessage(dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
	}

	m_LogWnd->AutoSave();
	dlg->PostMessage(WM_COMMAND,ID_WINDOW_CLOSE,0);
	return 0;
}

void CCreateThread::ReportSourceReadError(LPCSTR FileName)
{
	CCreateProgressDialog *Dlg = (CCreateProgressDialog*)m_ParentWnd;
	CString cs;

	cs = theSetting.m_Lang.Kai(KaiText::SourceReadFailed) + "\n" + FileName;
	Dlg->m_Message = cs;
	cs.Replace("\n"," ");
	m_LogWnd->AddMessage(LOG_ERROR,cs);
	PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
}

//   true : writing to OutputPath would destroy a file that goes into the image
bool CCreateThread::IsSourceFile(LPCSTR OutputPath)
{
	BY_HANDLE_FILE_INFORMATION Info;
	int i;

	if(!GetFileIdentity(OutputPath,Info)){
		return false;	//   does not exist yet
	}
	for(i=0;i<m_TrackList->GetItemCount();i++){
		if(m_TrackList->GetItemData(i) == 0 && m_TrackList->GetItemText(i,1) == "Mastering"){
			if(m_Dir != NULL && ContainsFile(m_Dir,Info)){
				return true;
			}
		} else if(IsSameFile(Info,m_TrackList->GetItemText(i,2))){
			return true;
		}
	}
	return false;
}

bool CCreateThread::CreateIso(void)
{
	CString CueSheet;
	CString cs;
	CCreateProgressDialog *Dlg = (CCreateProgressDialog*)m_ParentWnd;
	HANDLE hFile;
	DWORD TotalFrames,CurrentFrames,Percent;
	DWORD i;
	CIsoCreator iso;
	DWORD TrackType;
	DWORD PrevTrackType;
	DWORD read,wrote;
	BYTE Buffer[2352];
	CCheckSector edc;
	MSFAddress msf;

	m_LogWnd->AddMessage(LOG_INFO,MSG(63));
	Dlg->m_Message = MSG(63);
	PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
	if(IsSourceFile(m_CuePath) || IsSourceFile(m_ImgPath)){
		cs = theSetting.m_Lang.Kai(KaiText::OutputIsSource);
		m_LogWnd->AddMessage(LOG_ERROR,cs);
		Dlg->m_Message = cs;
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		return false;
	}

	if(CreateCueSheet(CueSheet)){
		FILE *fp;
		fp = fopen(m_CuePath,"w");
		if(fp == NULL){
			cs.Format(MSG(64),m_CuePath);
			m_LogWnd->AddMessage(LOG_ERROR,cs);
			Dlg->m_Message = cs;
			PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
			return false;
		} else {
			fprintf(fp,"FILE \"%s\" BINARY\n",m_ImgFileName);
			fprintf(fp,"%s",(LPCSTR)CueSheet);
			int writeErr = ferror(fp);
			if(fclose(fp) != 0 || writeErr != 0){
				cs.Format(MSG(64),m_CuePath);
				m_LogWnd->AddMessage(LOG_ERROR,cs);
				Dlg->m_Message = cs;
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
				return false;
			}
		}
	} else {
		m_LogWnd->AddMessage(LOG_ERROR,MSG(49));
		Dlg->m_Message = MSG(49);
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		return false;
	}



	//   initialize
	if(m_TrackList->GetItemData(0) == 0){
		iso.SetParams(m_VolumeLabel,theSetting.m_CopyProtectionSize);
		iso.CreateJolietHeader(m_Dir);
		iso.InitializeReading();
	}
	hFile = CreateFile(m_ImgPath,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
	if(hFile == INVALID_HANDLE_VALUE){
		cs.Format(MSG(64),m_ImgPath);
		m_LogWnd->AddMessage(LOG_ERROR,cs);
		Dlg->m_Message = cs;
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		return false;
	}

	//            Lead-In                    Pre-Gap   Main Data       Lead-Out
	TotalFrames = (m_TotalFrames > 0) ? m_TotalFrames : 1;
	CurrentFrames = 0;
	Percent = 0;

	//   write main data
	PrevTrackType = 0;
	for(i=0;i<(DWORD)(m_TrackList->GetItemCount());i++){
		TrackType = m_TrackList->GetItemData(i);
		if(m_StopFlag){
			break;
		}

		if(TrackType == 0){	//   data track
			//   DATA   ---------------------------------------------------
			CString tt;
			m_LogWnd->AddMessage(LOG_INFO,MSG(65));
			Dlg->m_Message = MSG(65);
			PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
			tt = m_TrackList->GetItemText(i,1);
			if(tt == "Mastering"){
				while(iso.GetHeaderFrame(Buffer)){
					if(m_StopFlag){
						break;
					}
					WriteFile(hFile,Buffer,2352,&wrote,NULL);
					if(wrote != 2352){
						Dlg->m_Message = MSG(44);
						m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						CloseHandle(hFile);
						return false;
					}
					CurrentFrames++;
					if(Percent < ((CurrentFrames * 100) / TotalFrames)){
						Percent = ((CurrentFrames * 100) / TotalFrames);
						Dlg->m_Progress.SetPos(Percent);
						Dlg->m_Percent.Format("%d%%",Percent);
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
					}
				}
#if COPY_PROTECTION
				while(iso.GetProtectionArea(Buffer)){
					if(m_StopFlag){
						break;
					}
					WriteFile(hFile,Buffer,2352,&wrote,NULL);
					if(wrote != 2352){
						Dlg->m_Message = MSG(44);
						m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						CloseHandle(hFile);
						return false;
					}
					CurrentFrames++;
					if(Percent < ((CurrentFrames * 100) / TotalFrames)){
						Percent = ((CurrentFrames * 100) / TotalFrames);
						Dlg->m_Progress.SetPos(Percent);
						Dlg->m_Percent.Format("%d%%",Percent);
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
					}
				}
#endif
				while(iso.OpenReadFile()){
					if(m_StopFlag) break;
					while(iso.GetFrame(Buffer)){
						if(m_StopFlag) break;
						WriteFile(hFile,Buffer,2352,&wrote,NULL);
						if(wrote != 2352){
							Dlg->m_Message = MSG(44);
							m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
							CloseHandle(hFile);
							return false;
						}
						CurrentFrames++;
						if(Percent < ((CurrentFrames * 100) / TotalFrames)){
							Percent = ((CurrentFrames * 100) / TotalFrames);
							Dlg->m_Progress.SetPos(Percent);
							Dlg->m_Percent.Format("%d%%",Percent);
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						}
					}
					iso.CloseReadFile();
				}
				if(!m_StopFlag && iso.HasReadError()){
					ReportSourceReadError(iso.GetReadErrorFile());
					CloseHandle(hFile);
					return false;
				}
			} else if(tt == "MODE1/2048"){
				HANDLE hFileRead;
				CString FileName;
				FileName = m_TrackList->GetItemText(i,2);
				hFileRead = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
				if(hFileRead == INVALID_HANDLE_VALUE){
					ReportSourceReadError(FileName);
					CloseHandle(hFile);
					return false;
				}
				while(1){
					if(m_StopFlag){
						break;
					}
					if(!ReadFile(hFileRead,Buffer+16,2048,&read,NULL)){
						ReportSourceReadError(FileName);
						CloseHandle(hFileRead);
						CloseHandle(hFile);
						return false;
					}
					if(read < 2048){
						break;
					}
					msf = CurrentFrames + 150;
					edc.Mode1Raw(Buffer,msf.Minute,msf.Second,msf.Frame);
					WriteFile(hFile,Buffer,2352,&wrote,NULL);
					if(wrote != 2352){
						Dlg->m_Message = MSG(44);
						m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						CloseHandle(hFileRead);
						CloseHandle(hFile);
						return false;
					}
					CurrentFrames++;
					if(Percent < ((CurrentFrames * 100) / TotalFrames)){
						Percent = ((CurrentFrames * 100) / TotalFrames);
						Dlg->m_Progress.SetPos(Percent);
						Dlg->m_Percent.Format("%d%%",Percent);
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
					}
				}
				CloseHandle(hFileRead);
			} else if(tt == "MODE1/2352" || tt == "MODE2/2352"){
				HANDLE hFileRead;
				CString FileName;
				FileName = m_TrackList->GetItemText(i,2);
				hFileRead = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
				if(hFileRead == INVALID_HANDLE_VALUE){
					ReportSourceReadError(FileName);
					CloseHandle(hFile);
					return false;
				}
				while(1){
					if(m_StopFlag){
						break;
					}
					if(!ReadFile(hFileRead,Buffer,2352,&read,NULL)){
						ReportSourceReadError(FileName);
						CloseHandle(hFileRead);
						CloseHandle(hFile);
						return false;
					}
					if(read < 2352){
						break;
					}
					WriteFile(hFile,Buffer,2352,&wrote,NULL);
					if(wrote != 2352){
						Dlg->m_Message = MSG(44);
						m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						CloseHandle(hFileRead);
						CloseHandle(hFile);
						return false;
					}
					CurrentFrames++;
					if(Percent < ((CurrentFrames * 100) / TotalFrames)){
						Percent = ((CurrentFrames * 100) / TotalFrames);
						Dlg->m_Progress.SetPos(Percent);
						Dlg->m_Percent.Format("%d%%",Percent);
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
					}
				}
				CloseHandle(hFileRead);
			}
			if(m_StopFlag){
				break;
			}
			PrevTrackType = TrackType;

		} else {			//   audio track
			//   AUDIO   ---------------------------------------------------
			HANDLE hFileRead;
			CString FileName;

			cs.Format(MSG(66),i+1);
			m_LogWnd->AddMessage(LOG_INFO,cs);
			Dlg->m_Message = cs;
			PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);

			if(i == 1 && PrevTrackType == 0){
				int j;
				memset(Buffer,0,2352);
				for(j=0;j<150;j++){
					WriteFile(hFile,Buffer,2352,&wrote,NULL);
					if(wrote != 2352){
						Dlg->m_Message = MSG(44);
						m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						CloseHandle(hFile);
						return false;
					}
					CurrentFrames++;
					if(Percent < ((CurrentFrames * 100) / TotalFrames)){
						Percent = ((CurrentFrames * 100) / TotalFrames);
						Dlg->m_Progress.SetPos(Percent);
						Dlg->m_Percent.Format("%d%%",Percent);
						PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
					}
				}
			}

			FileName = m_TrackList->GetItemText(i,2);
			hFileRead = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
			if(SkipAudioHeader(hFileRead)){
				while(1){
					if(m_StopFlag){
						break;
					}
					if(!ReadFile(hFileRead,Buffer,2352,&read,NULL)){
						ReportSourceReadError(FileName);
						CloseHandle(hFileRead);
						CloseHandle(hFile);
						return false;
					}
					if(read == 2352){
						WriteFile(hFile,Buffer,2352,&wrote,NULL);
						if(wrote != 2352){
							Dlg->m_Message = MSG(44);
							m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
							CloseHandle(hFileRead);
							CloseHandle(hFile);
							return false;
						}
						CurrentFrames++;
						if(Percent < ((CurrentFrames * 100) / TotalFrames)){
							Percent = ((CurrentFrames * 100) / TotalFrames);
							Dlg->m_Progress.SetPos(Percent);
							Dlg->m_Percent.Format("%d%%",Percent);
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						}
					} else if(read > 0){
						memset(Buffer + read,0,2352 - read);
						WriteFile(hFile,Buffer,2352,&wrote,NULL);
						if(wrote != 2352){
							Dlg->m_Message = MSG(44);
							m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
							CloseHandle(hFileRead);
							CloseHandle(hFile);
							return false;
						}
						CurrentFrames++;
						if(Percent < ((CurrentFrames * 100) / TotalFrames)){
							Percent = ((CurrentFrames * 100) / TotalFrames);
							Dlg->m_Progress.SetPos(Percent);
							Dlg->m_Percent.Format("%d%%",Percent);
							PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
						}
					} else {
						break;
					}
				}
			} else {
				ReportSourceReadError(FileName);
				if(hFileRead != INVALID_HANDLE_VALUE){
					CloseHandle(hFileRead);
				}
				CloseHandle(hFile);
				return false;
			}
			if(hFileRead != INVALID_HANDLE_VALUE){
				CloseHandle(hFileRead);
			}
			PrevTrackType = TrackType;
		}
		if(m_StopFlag){
			break;
		}
	}

	//   write post gap at only data track image
	if(m_TrackList->GetItemCount() == 1 && m_TrackList->GetItemData(0) == 0){
		int j;
		for(j=0;j<150;j++){
			iso.CreateZeroSector(Buffer);
			WriteFile(hFile,Buffer,2352,&wrote,NULL);
			if(wrote != 2352){
				Dlg->m_Message = MSG(44);
				m_LogWnd->AddMessage(LOG_ERROR,MSG(44));
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
				CloseHandle(hFile);
				return false;
			}
			CurrentFrames++;
			if(Percent < ((CurrentFrames * 100) / TotalFrames)){
				Percent = ((CurrentFrames * 100) / TotalFrames);
				Dlg->m_Progress.SetPos(Percent);
				Dlg->m_Percent.Format("%d%%",Percent);
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
			}
		}
	}

	CloseHandle(hFile);
	return true;
}

void CCreateThread::CreateFileName(void)
{
	CString base = m_FileName ? m_FileName : "";
	int lastSlash = -1;
	int lastDot = -1;
	const BYTE *s = (const BYTE*)(LPCSTR)base;
	for(int i = 0; s[i] != '\0'; ){
		if((s[i] >= 0x81 && s[i] <= 0x9f) || (s[i] >= 0xe0 && s[i] <= 0xfc)){
			if(s[i+1] == '\0') break;
			i += 2;
			continue;
		}
		if(s[i] == '\\' || s[i] == '/'){
			lastSlash = i;
		} else if(s[i] == '.'){
			lastDot = i;
		}
		i++;
	}
	if(lastDot > lastSlash){
		base = base.Left(lastDot);
	}

	//   create cue file name
	m_CuePath.Format("%s.cue",(LPCSTR)base);
	m_CueFileName = (LPCSTR)m_CuePath + (lastSlash >= 0 ? lastSlash + 1 : 0);

	//   create image file name
	m_ImgPath.Format("%s.bin",(LPCSTR)base);
	m_ImgFileName = (LPCSTR)m_ImgPath + (lastSlash >= 0 ? lastSlash + 1 : 0);
}

bool CCreateThread::CreateCueSheet(CString &CueSheet)
{
	CCreateProgressDialog *Dlg = (CCreateProgressDialog*)m_ParentWnd;
	int i;
	DWORD TrackType;
	DWORD lba;
	CString cs;
	DWORD PrevTrackType;
	MSFAddress msf;

	CueSheet = "";

	PrevTrackType = 0;
	lba = 0;
	for(i=0;i<m_TrackList->GetItemCount();i++){
		TrackType = m_TrackList->GetItemData(i);
		if(TrackType == 0){	//   data track
			CString tt;
			tt = m_TrackList->GetItemText(i,1);
			if(i != 0){
				m_LogWnd->AddMessage(LOG_ERROR,MSG(53));
				return false;
			}
			if(tt == "Mastering"){
				CIsoCreator iso;
				cs.Format("  TRACK 01 MODE1/2352\n");
				CueSheet += cs;
				cs.Format("    INDEX 01 00:00:00\n");
				CueSheet += cs;
				iso.SetParams(m_VolumeLabel,theSetting.m_CopyProtectionSize);
				iso.CreateJolietHeader(m_Dir);

				lba += iso.GetImageSize();
			} else {
				DWORD FileSize;
				HANDLE hFile;
				CString cs;
				cs = m_TrackList->GetItemText(i,2);
				hFile = CreateFile(cs,0,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
				if(hFile == INVALID_HANDLE_VALUE){
					m_LogWnd->AddMessage(LOG_ERROR,MSG(43));
					return false;
				}
				FileSize = GetFileSize(hFile,NULL);
				CloseHandle(hFile);
				if(FileSize == INVALID_FILE_SIZE){
					m_LogWnd->AddMessage(LOG_ERROR,MSG(43));
					return false;
				}
				if(tt == "MODE1/2048"){
					cs.Format("  TRACK 01 MODE1/2352\n");
					lba += FileSize / 2048;
				} else if(tt == "MODE1/2352"){
					cs.Format("  TRACK 01 MODE1/2352\n");
					lba += FileSize / 2352;
				} else if(tt == "MODE2/2352"){
					cs.Format("  TRACK 01 MODE2/2352\n");
					lba += FileSize / 2352;
				}
				CueSheet += cs;
				cs.Format("    INDEX 01 00:00:00\n");
				CueSheet += cs;
			}
			PrevTrackType = TrackType;
		} else {			//   audio track
			HANDLE hFile;
			CString FileName;

			cs.Format("  TRACK %02d AUDIO\n",i+1);
			CueSheet += cs;
			if(i == 1 && PrevTrackType == 0){
				msf = lba;
				cs.Format("    INDEX 00 %02d:%02d:%02d\n",msf.Minute,msf.Second,msf.Frame);
				CueSheet += cs;
				lba += 150;
				msf = lba;
			}
			msf = lba;
			cs.Format("    INDEX 01 %02d:%02d:%02d\n",msf.Minute,msf.Second,msf.Frame);
			CueSheet += cs;

			FileName = m_TrackList->GetItemText(i,2);
			hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
			if(SkipAudioHeader(hFile)){
				DWORD np,ep,size;
				np = SetFilePointer(hFile,0,NULL,FILE_CURRENT);
				ep = SetFilePointer(hFile,0,NULL,FILE_END);
				size = ep - np;

				lba += size / 2352;
				if(size % 2352){
					lba++;
				}
			} else {
				cs.Format(MSG(54),i+1);
				m_LogWnd->AddMessage(LOG_ERROR,cs);
				if(hFile != INVALID_HANDLE_VALUE){
					CloseHandle(hFile);
				}
				return false;
			}
			CloseHandle(hFile);
			PrevTrackType = TrackType;
		}
	}
	m_TotalFrames = lba;
	return true;
}

struct t_chunk{
	DWORD	chunk_id;
	DWORD	chunk_size;
};

bool CCreateThread::SkipAudioHeader(HANDLE hFile)
{
	if(hFile == INVALID_HANDLE_VALUE){
		return false;
	}

	struct t_chunk ch;
	DWORD read;
	DWORD format;

	read = 0;
	if(!ReadFile(hFile,&ch,sizeof(ch),&read,NULL) || read != sizeof(ch) || ch.chunk_id != 'FFIR'){
		return false;
	}
	read = 0;
	if(!ReadFile(hFile,&format,sizeof(format),&read,NULL) || read != sizeof(format) || format != 'EVAW'){
		return false;
	}

	while(1){
		read = 0;
		if(!ReadFile(hFile,&ch,sizeof(ch),&read,NULL) || read != sizeof(ch)){
			return false;
		}
		if(ch.chunk_id == 'atad'){
			break;
		}
		DWORD skip = ch.chunk_size + (ch.chunk_size & 1);
		if(SetFilePointer(hFile,skip,NULL,FILE_CURRENT) == INVALID_SET_FILE_POINTER){
			return false;
		}
	}

	return true;
}

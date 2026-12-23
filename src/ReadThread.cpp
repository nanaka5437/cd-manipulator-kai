#include "StdAfx.h"
#include "Resource.h"
#include "readthread.h"
#include "ReadProgressDialog.h"
#include "Setting.h"

#include "CheckSector.h"
#include "SptiDriver.h"
#include "MixedDisc.h"
#include <algorithm>

namespace {
constexpr int batchSectors=24;
struct BatchCommand {
	BYTE sectorType;
	BYTE fields;
	bool useMsf;
};

// The same READ CD variants as the selected single-sector command.
constexpr BatchCommand audioCommands[] = {
	{0,0,false}, {1,0x10,false}, {1,0x10,true},
	{0,0x10,false}, {0,0x10,true}, {0,0xf8,false}, {0,0xf8,true}
};

bool ReadProgramBatch(CSptiDriver& drive,DWORD frame,int count,const BatchCommand& format,
                      BYTE* buffer,SRB_ExecSCSICmd& cmd)
{
	cmd={};
	cmd.SRB_BufLen=DWORD(count*2352);
	cmd.SRB_BufPointer=buffer;
	cmd.SRB_CDBLen=12;
	cmd.SRB_Flags=SRB_DIR_IN;
	cmd.CDBByte[0]=format.useMsf ? 0xb9 : 0xbe;
	cmd.CDBByte[1]=BYTE(format.sectorType<<2);
	cmd.CDBByte[9]=format.fields;
	if(format.useMsf){
		MSFAddress at,stop;
		at=frame;
		stop=frame+count;
		cmd.CDBByte[3]=at.Minute;
		cmd.CDBByte[4]=at.Second;
		cmd.CDBByte[5]=at.Frame;
		cmd.CDBByte[6]=stop.Minute;
		cmd.CDBByte[7]=stop.Second;
		cmd.CDBByte[8]=stop.Frame;
	} else {
		const DWORD lba=frame-150;
		for(int i=0;i<4;++i) cmd.CDBByte[5-i]=BYTE(lba>>(8*i));
		cmd.CDBByte[8]=BYTE(count);
	}
	return drive.ExactRead(cmd,15);
}
}
#define PGB(a) ((BYTE *)(((DWORD)(a) + 0x0f) & ~0x0f))
static LPCSTR AudioMethod[11][2]={
	{"READ D8","A"},
	{"MMC READ CDDA LBA","B"},
	{"MMC READ CDDA MSF","B"},
	{"MMC LBA","C"},
	{"MMC MSF","C"},
	{"MMC LBA(RAW)","D"},
	{"MMC MSF(RAW)","D"},
	{"READ(10)","E"},
	{"READ D4(10)","X"},
	{"READ D4(12)","X"},
	{"READ D5","X"},
};

//   Thread function for CReadThread
static DWORD WINAPI ReadThread(LPVOID Thread)
{
	DWORD RetValue;

	RetValue = ((CReadThread*)Thread)->ThreadFunction();


	ExitThread(RetValue);
	return RetValue;
}

DWORD CReadThread::ThreadFunction(void)
{
	DWORD RetValue=0;
	m_ChdCue.Empty();
	m_ChdCueText.clear();
	CReadProgressDialog *Dlg = (CReadProgressDialog*)m_ParentWnd;

	m_ErrorCount = 0;

	if(m_MixedDisc){
		RetValue = ReadMixedDisc();
	} else if(m_ReadImage){
		if(theSetting.m_ReadEngine == 0){
			RetValue = ReadDiscSS();
		} else if(theSetting.m_ReadEngine == 1){
			RetValue = ReadDiscMS();
#if ALPHA_MODE
		} else if(theSetting.m_ReadEngine == 2){
			RetValue = ReadDiscAlpha();
#endif
		} else if(theSetting.m_ReadEngine == 3){
			RetValue = CompareData();
		}
	} else {
		RetValue = ReadTrack();
	}
	m_CD->SetErrorCorrectMode(true);		//   check & correct MODE1 ECC/EDC
	if(RetValue && !m_StopFlag && m_CreateChdAfterRead) CreateChd();
	m_Success = false;
	if(!m_StopFlag){
		if(!m_MixedDisc || RetValue){
			Dlg->m_Percent = "100%";
			Dlg->m_Progress.SetPos(100);
		}
		if(RetValue){
			if(theSetting.m_IgnoreError && m_ErrorCount > 0){
				CString cs;
				cs.Format(MSG(98),m_ErrorCount);
				m_LogWnd->AddMessage(LOG_NORMAL,cs);
			}
			Dlg->m_Message = MSG(99);
			m_LogWnd->AddMessage(LOG_NORMAL,MSG(99));
			m_Success = true;
			PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		}
	}
	m_LogWnd->AutoSave();
	Dlg->PostMessage(WM_COMMAND,ID_WINDOW_CLOSE,0);

	return RetValue;
}

DWORD CReadThread::ReadTrack(void)
{
	TableOfContents *Toc;
	CReadProgressDialog *Dlg = (CReadProgressDialog*)m_ParentWnd;
	int track,FileType;
	CString FileName;
	CString cs,tmp;

	Dlg->m_Progress.SetRange(0,100);

	cs.Format("%s : Rip tracks",MSG(136));
	m_LogWnd->AddMessage(LOG_NORMAL,cs);

	if(theSetting.m_AutoDetectMethod){
		DetectReadCommand();
	}
	m_CD->SetErrorCorrectMode(true);		//   check & correct MODE1 ECC/EDC

	if(m_StopFlag) return 0;

	Toc = m_CD->GetTOC();
	for(track = 0;track < Toc->m_LastTrack;track++){
		if(Toc->m_Track[track].m_SelectFlag){
			if(Toc->m_Track[track].m_TrackType == TRACKTYPE_AUDIO){
				FileName.Format("%s%02d.wav",m_FileName,track+1);
				FileType = FILE_AUDIO;
			} else {
				FileName.Format("%s%02d.iso",m_FileName,track+1);
				FileType = FILE_DATA;
			}

			if(!m_ImageFile.Open(FileName,FileType)){
				cs.Format(MSG(100),(LPCSTR)FileName);
				m_LogWnd->AddMessage(LOG_ERROR,cs);
				Dlg->m_Message = cs;
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
				return 0;
			} else {
				if(Toc->m_Track[track].m_TrackType == TRACKTYPE_AUDIO){
					cs.Format(MSG(103),track+1,AudioMethod[theSetting.m_ReadAudioMethod][0]);
				} else {
					cs.Format(MSG(104),track+1);
				}
				cs += tmp;
				m_LogWnd->AddMessage(LOG_INFO,cs);
				Dlg->m_Message = cs;
				Dlg->SetTrackProgress(track+1,Toc->m_LastTrack);
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
				cs.Format(MSG(105),FileName);
				m_LogWnd->AddMessage(LOG_INFO,cs);

				bool readOk = ReadCD(Toc->m_Track[track].m_MSF,Toc->m_Track[track].m_EndMSF,Toc->m_Track[track].m_TrackType);
				m_ImageFile.Close();
				if(!CheckImageWritten(FileName) || !readOk){
					return 0;
				}
				if(m_StopFlag){
					break;
				}
			}
		}
	}

	return 1;
}

CReadThread::CReadThread(void)
{
	int i, c, crc;

	//   generate crc table
	for (i = 0; i < 256; i++){
		crc = i << 8;
		for (c = 0; c < 8; c++){
			if (crc & 0x8000)
				crc = (crc << 1) ^ 0x1021;
			else
				crc = (crc << 1);
		}
		m_SubcodeCRCTable[i] = crc & 0xffff;
	}

	//   clear members
	m_StopFlag = false;
	m_hThread = NULL;
	m_CD = NULL;
	m_LogWnd = NULL;
	m_ParentWnd = NULL;
	m_CDTextLength = 0;
	m_ImgFileName = NULL;
	m_CueFileName = NULL;
}

CReadThread::~CReadThread(void)
{
	StopThread();
}

void CReadThread::StartThread(void)
{
	StopThread();
	m_CurrentTrackType = -1;
	m_hThread = CreateThread(NULL,0,ReadThread,this,0,&m_ThreadID);
	if(m_hThread == NULL){
		return;
	}
	SetThreadPriority(m_hThread,THREAD_PRIORITY_NORMAL);
}

void CReadThread::StopThread(void)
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

//   false : the image is incomplete, for example because the disk is full
bool CReadThread::CheckImageWritten(LPCSTR FileName)
{
	CReadProgressDialog *Dlg = (CReadProgressDialog*)m_ParentWnd;
	CString cs;

	if(!m_ImageFile.HasWriteError()){
		return true;
	}
	cs.Format("%s\n%s",(LPCSTR)MSG(61),FileName);
	Dlg->m_Message = cs;
	cs.Replace("\n"," : ");
	m_LogWnd->AddMessage(LOG_ERROR,cs);
	PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
	return false;
}

bool CReadThread::CreateCueSheet(void)
{
	CReadProgressDialog *Dlg = (CReadProgressDialog*)m_ParentWnd;
	FILE *fp;
	TableOfContents *Toc;
	MSFAddress PrevAddr,Tmp;
	DWORD HeadLBA;
	int track;

	fp = fopen(m_CuePath,"w");
	if(fp == NULL){
		CString cs;
		cs.Format(MSG(106),m_CueFileName);
		m_LogWnd->AddMessage(LOG_ERROR,cs);
		Dlg->m_Message = cs;
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		return false;
	}

	Toc = m_CD->GetTOC();
	PrevAddr = 150;
	HeadLBA = 150;
	fprintf(fp,"FILE \"%s\" BINARY\n",m_ImgFileName);

	for(track = 0;track < Toc->m_LastTrack;track++){
		if(Toc->m_Track[track].m_TrackType == TRACKTYPE_AUDIO){
			fprintf(fp,"  TRACK %02d AUDIO\n",track + 1);
		} else if(Toc->m_Track[track].m_TrackType == TRACKTYPE_DATA){
			fprintf(fp,"  TRACK %02d MODE1/2352\n",track + 1);
		} else if(Toc->m_Track[track].m_TrackType == TRACKTYPE_DATA_2){
			fprintf(fp,"  TRACK %02d MODE2/2352\n",track + 1);
		}
		if(!(PrevAddr.GetByLBA() == Toc->m_Track[track].m_MSF.GetByLBA())){
			Tmp = PrevAddr - 150;
			fprintf(fp,"    INDEX 00 %02d:%02d:%02d\n",Tmp.Minute,Tmp.Second,Tmp.Frame);
		}
		Tmp = Toc->m_Track[track].m_MSF.GetByLBA() - HeadLBA;
		fprintf(fp,"    INDEX 01 %02d:%02d:%02d\n",Tmp.Minute,Tmp.Second,Tmp.Frame);
		PrevAddr = Toc->m_Track[track].m_EndMSF;
	}
	const bool writeFailed=ferror(fp)!=0;
	if(fclose(fp)!=0 || writeFailed){
		CString cs;
		cs.Format(MSG(106),m_CueFileName);
		m_LogWnd->AddMessage(LOG_ERROR,cs);
		Dlg->m_Message = cs;
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		return false;
	}
	m_ChdCue=m_CuePath;

	{
		CString cs;
		cs.Format(MSG(107),m_CuePath);
		m_LogWnd->AddMessage(LOG_NORMAL,cs);
	}
	return true;
}

std::vector<CString> CReadThread::GetOutputFiles(LPCSTR FileName,const TableOfContents &Toc)
{
	std::vector<CString> Files;
	CString base = FileName;

	if(theSetting.m_TestReadMode || theSetting.m_ReadEngine == 3){
		return Files;		//   test reading and comparing do not write
	}
	int dotPos = base.ReverseFind('.');
	int slashPos = base.ReverseFind('\\');
	if(dotPos > slashPos){
		base = base.Left(dotPos);
	}
	if(theSetting.m_ReadEngine == 1){
		Files.push_back(FileName);
		if(Toc.m_LastTrack > 0 && Toc.m_Track[Toc.m_LastTrack-1].m_Session == 1){
			Files.push_back(base + ".cue");
		}
		Files.push_back(base + ".img");
		Files.push_back(base + ".sub");
		if(theSetting.m_AnalyzePregap && CString(FileName).Right(4).CompareNoCase(".ccd") != 0){
			Files.push_back(base + ".pre");
		}
	} else {
		Files.push_back(base + ".cue");
		Files.push_back(base + ".img");
	}
	return Files;
}

void CReadThread::CreateFileName(void)
{
	CString basePath = m_FileName;
	if(basePath.Find('\\') < 0){
		basePath = ".\\" + basePath;
	}

	//   create CDM toc file name
	m_CCDPath = basePath;

	//   create base file name
	int dotPos = basePath.ReverseFind('.');
	int slashPos = basePath.ReverseFind('\\');
	if(dotPos > slashPos){
		basePath = basePath.Left(dotPos);
	}

	//   create cue file name
	m_CuePath.Format("%s.cue",(LPCSTR)basePath);
	m_CueFileName = (LPCSTR)m_CuePath;
	{
		const BYTE *q = (const BYTE*)((LPCSTR)m_CuePath);
		while(*q != '\0'){
			if((*q >= 0x80 && *q <= 0x9f) || *q >= 0xe0){
				if(q[1] == '\0') break;
				q += 2;
				continue;
			}
			if(*q == '\\'){
				m_CueFileName = (LPCSTR)(q+1);
			}
			q++;
		}
	}

	//   create image file name
	m_ImgPath.Format("%s.img",(LPCSTR)basePath);
	m_ImgFileName = (LPCSTR)m_ImgPath;
	{
		const BYTE *q = (const BYTE*)((LPCSTR)m_ImgPath);
		while(*q != '\0'){
			if((*q >= 0x80 && *q <= 0x9f) || *q >= 0xe0){
				if(q[1] == '\0') break;
				q += 2;
				continue;
			}
			if(*q == '\\'){
				m_ImgFileName = (LPCSTR)(q+1);
			}
			q++;
		}
	}

	//   create subcode file name
	m_SubPath.Format("%s.sub",(LPCSTR)basePath);

	//   create pregap file name
	m_PREPath.Format("%s.pre",(LPCSTR)basePath);

	//   create temporary file name
	m_TmpPath.Format("%s.tmp",(LPCSTR)basePath);
	m_TmpSubPath.Format("%s.tms",(LPCSTR)basePath);
}

DWORD CReadThread::GetTime(void)
{
	SYSTEMTIME st;

	GetSystemTime(&st);

	return st.wMilliseconds + 1000 * (st.wSecond + 60 * (st.wMinute + 60 * (st.wHour + 24 * (st.wDay + 365 * st.wYear))));
}

bool CReadThread::ReadVerificationAudio(int lba,int count,BYTE* buffer,bool alternate)
{
	if(m_StopFlag || !theSetting.m_UseSPTI) return false;
	const int method=theSetting.m_ReadAudioMethod;
	if(method<1 || method>2) return false;
	SRB_ExecSCSICmd cmd;
	auto& drive=*static_cast<CSptiDriver*>(m_CD->GetAspiCtrl());
	const auto& format=audioCommands[alternate ? 3-method : method];
	const bool ok=ReadProgramBatch(drive,lba+150,count,format,buffer,cmd);
	return ok && !m_StopFlag;
}

bool CReadThread::ReadCD(MSFAddress Start, MSFAddress End,int TrackType,bool allowBatch,int boundaryGuard)
{
	CReadProgressDialog *Dlg = (CReadProgressDialog*)m_ParentWnd;
	DWORD lba,lbaStart,lbaEnd;
	MSFAddress msf;
	DWORD Percent;
	BYTE *Buffer,B[2352 + 12 + 15];
	bool RetFlag;
	BYTE TrackMode;
	int BurstErrorCount;

	BYTE* const singleBuffer=PGB(B);
	if(TrackType == TRACKTYPE_DATA_2){
		//   the TOC keeps this type after the disc was read once
		TrackType = TRACKTYPE_DATA;
	}
	lbaStart = Start.GetByLBA();
	lbaEnd = End.GetByLBA();
	const DWORD batchEnd=lbaEnd-(std::min)(DWORD(boundaryGuard),lbaEnd-lbaStart);
	const int method=theSetting.m_ReadAudioMethod;
	const BatchCommand format=TrackType==TRACKTYPE_DATA ? BatchCommand{0,0xf8,true} :
		(method>0 && method<7 ? audioCommands[method] : BatchCommand{});
	bool batchEnabled=allowBatch && theSetting.m_UseSPTI && lbaStart>=150 && format.fields!=0;
	alignas(16) std::array<mixed::Sector,batchSectors> batch;
	int nextBuffered=0, buffered=0;

	Dlg->m_Progress.SetPos(0);
	Percent = 0;
	m_TrackMode = 0;
	BurstErrorCount = 0;

	//   view read speed
	if(m_CurrentTrackType != TrackType){
		if(TrackType == TRACKTYPE_DATA){
			m_CD->SetSpeed(theSetting.m_Speed_Data,0xff);
			if(theSetting.m_Speed_Data == 0xff){
				Dlg->m_Multi = "Max";
			} else {
				Dlg->m_Multi.Format("x%d",theSetting.m_Speed_Data);
			}
		} else {
			m_CD->SetSpeed(theSetting.m_Speed_Audio,0xff);
			if(theSetting.m_Speed_Audio == 0xff){
				Dlg->m_Multi = "Max";
			} else {
				Dlg->m_Multi.Format("x%d",theSetting.m_Speed_Audio);
			}
		}
		PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
		m_CurrentTrackType = TrackType;
	}

	TrackMode = 0;
	for(lba = lbaStart;lba < lbaEnd;lba++){
		if(m_StopFlag){
			return false;
		}
		msf = lba;
		Buffer=singleBuffer;
		if(nextBuffered==buffered && batchEnabled && lba>lbaStart && lba<batchEnd){
			const int count=int((std::min)(DWORD(batchSectors),batchEnd-lba));
			if(count>1){
				SRB_ExecSCSICmd cmd;
				auto& drive=*static_cast<CSptiDriver*>(m_CD->GetAspiCtrl());
				buffered=0;
				nextBuffered=0;
				if(ReadProgramBatch(drive,lba,count,format,batch.front().data(),cmd)){
					for(;buffered<count;++buffered){
						if(TrackType==TRACKTYPE_DATA &&
						   (!mixed::dataHeader(batch[buffered],int(lba)-150+buffered) ||
						    batch[buffered][15]!=TrackMode)) break;
					}
				} else if((cmd.SenseArea[2]&15)==6 && cmd.SenseArea[12]==0x28){
					m_LogWnd->AddMessage(LOG_ERROR,"Disc changed during batch read.");
					return false;
				}
				if(m_StopFlag) return false;
				batchEnabled=buffered==count;
			}
		}

		//   read
		if(nextBuffered<buffered){
			Buffer=batch[nextBuffered++].data();
			RetFlag=true;
			++m_BatchedSectors;
		} else if(TrackType == TRACKTYPE_DATA){
			RetFlag = m_CD->ReadCDRaw(msf,Buffer);
			if(RetFlag == false && (lba+150) >= lbaEnd){
				Dlg->SetReadStatus(KaiText::ReadRetrySector,int(lba)-150);
				RetFlag = m_CD->ReadCDAudio(msf,Buffer);
				Dlg->ClearReadStatus();
				if(RetFlag){
					TrackType = TRACKTYPE_AUDIO;
				}
			}
		} else {
			RetFlag = m_CD->ReadCDAudio(msf,Buffer);
			if(RetFlag == false && (lba+150) >= lbaEnd){
				Dlg->SetReadStatus(KaiText::ReadRetrySector,int(lba)-150);
				RetFlag = m_CD->ReadCDRaw(msf,Buffer);
				Dlg->ClearReadStatus();
				if(RetFlag){
					TrackType = TRACKTYPE_DATA;
				}
			}
		}

		//   error recovery
		if(RetFlag == false && TrackType == TRACKTYPE_DATA && (lbaEnd - lba) <= 149){
			CString cs;

			memset(Buffer,0,2352);
			if(TrackMode == 2){
				const BYTE MODE2Sync[23] = {
					0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x02,
					0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x20};

				memcpy(Buffer,MODE2Sync,sizeof(MODE2Sync));
				Buffer[0x000c] = ((msf.Minute / 10) * 0x10) + (msf.Minute % 10);
				Buffer[0x000d] = ((msf.Second / 10) * 0x10) + (msf.Second % 10);
				Buffer[0x000e] = ((msf.Frame  / 10) * 0x10) + (msf.Frame  % 10);

				//   set edc
				Buffer[0x092c] = 0x3f;
				Buffer[0x092d] = 0x13;
				Buffer[0x092e] = 0xb0;
				Buffer[0x092f] = 0xbe;
			} else if(TrackMode == 1){
				CCheckSector edc;
				edc.Mode1Raw(Buffer,msf.Minute,msf.Second,msf.Frame);
			}
			RetFlag = true;

			cs.Format("%02d:%02d.%02d(%6ld) %s",msf.Minute,msf.Second,msf.Frame,lba,MSG(108));
			m_LogWnd->AddMessage(LOG_WARNING,cs);
		} else if(RetFlag == false && TrackMode != 0){
			const BYTE MODE1Sync[16] = {
				0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x01};

			memset(Buffer,0x55,2352);
			memcpy(Buffer,MODE1Sync,16);

			Buffer[0x000c] = ((msf.Minute / 10) * 0x10) + (msf.Minute % 10);
			Buffer[0x000d] = ((msf.Second / 10) * 0x10) + (msf.Second % 10);
			Buffer[0x000e] = ((msf.Frame  / 10) * 0x10) + (msf.Frame  % 10);
			if(TrackMode == 2){
				Buffer[0x000f] = 0x02;
			}
		} else if(RetFlag == false){
			memset(Buffer,0,2352);
		}

		//   ignore error(s)
		if(RetFlag == false && theSetting.m_IgnoreError == true){
			CString cs;
			cs.Format("%02d:%02d.%02d(%6ld) %s",msf.Minute,msf.Second,msf.Frame,lba,MSG(109));
			m_LogWnd->AddMessage(LOG_WARNING,cs);
			RetFlag = true;

			m_ErrorCount++;
			BurstErrorCount++;
		} else {
			BurstErrorCount = 0;
		}

		//   write
		if(RetFlag){
			//   reading is successful
			if(TrackType == TRACKTYPE_DATA){
				TrackMode = Buffer[0x0f];
				if(m_TrackMode == 0){
					m_TrackMode = TrackMode;
				}
			} else if(TrackType == TRACKTYPE_AUDIO && theSetting.m_SwapChannel == true){
				int i;
				short tmp,*p;
				for(i=0;i<2352;i+=4){
					p = (short*)(Buffer+i);
					tmp = p[0];
					p[0] = p[1];
					p[1] = tmp;
				}
			}
			m_ImageFile.Write(Buffer);
			if(BurstErrorCount > theSetting.m_BurstErrorCount && theSetting.m_BurstErrorScan){
				DWORD ErrorStart;
				ErrorStart = lba;
				Dlg->SetReadStatus(KaiText::ReadScanErrors,int(lba)-150);
				lba = BurstErrorScan(lba,End.GetByLBA(),TrackType,TrackMode);
				Dlg->ClearReadStatus();
				m_ErrorCount += lba - ErrorStart;
			}
			if(m_ImageFile.HasWriteError()){
				return false;	//   reported by the caller
			}
		} else {
			//   reading is failure
			CString cs;
			DWORD ErrorCode;
			cs.Format("%02d:%02d.%02d(%6ld) %s",msf.Minute,msf.Second,msf.Frame,lba,MSG(110));
			m_LogWnd->AddMessage(LOG_ERROR,cs);
			ErrorCode = m_CD->GetErrorStatus();
			cs.Format("ErrorCode : %d  SK:%02X ASC:%02X ASCQ:%02X",
				ErrorCode & 0xff,
				(ErrorCode >> 24) & 0xff,
				(ErrorCode >> 16) & 0xff,
				(ErrorCode >> 8) & 0xff
				);
			m_LogWnd->AddMessage(LOG_ERROR,cs);
			return false;
		}

		//   display
		{
			DWORD p;
			p = (lbaEnd > lbaStart) ? (((lba - lbaStart) * 100) / (lbaEnd - lbaStart)) : 100;
			if(p != Percent){
				Percent = p;
				Dlg->m_Percent.Format("%d%%",Percent);
				PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);
				Dlg->m_Progress.SetPos((int)Percent);
			}
		}
	}

	Dlg->m_Progress.SetPos(100);
	Dlg->m_Percent = "100%";
	PostMessage(Dlg->m_hWnd,WM_COMMAND,ID_UPDATE_DIALOG,0);

	return true;
}

void CReadThread::DetectReadCommand(void)
{
	TableOfContents *Toc;
	int i,j;
	int Command;
	MSFAddress msf;
	BYTE Buffer[2352];
	CString cs;

	Toc = m_CD->GetTOC();
	for(i = 0;i < Toc->m_LastTrack;i++){
		if(Toc->m_Track[i].m_TrackType == TRACKTYPE_AUDIO){
			msf = Toc->m_Track[i].m_MSF;
			break;
		}
	}
	if(i == Toc->m_LastTrack){
		return;
	}

	m_LogWnd->AddMessage(LOG_INFO,MSG(111));

	Command = -1;
	for(i=0;i<11;i++){
		memset(Buffer,0x55,2352);
		theSetting.m_ReadAudioMethod = i;
		if(m_CD->ReadCDAudio(msf,Buffer)){
			for(j=0;j<2352;j++){
				if(Buffer[j] != 0x55){
					break;
				}
			}
			if(j < 2352){
				cs.Format(MSG(112),AudioMethod[i][0]);
				m_LogWnd->AddMessage(LOG_NORMAL,cs);

				if(Command == -1){
					Command = i;
				}
				if(*AudioMethod[Command][1] > *AudioMethod[i][1]){
					Command = i;
				}
				break;
			}
		}
	}
	if(Command == -1){
		Command = 0;
		m_LogWnd->AddMessage(LOG_ERROR,MSG(113));
	}
	theSetting.m_ReadAudioMethod = Command;
}


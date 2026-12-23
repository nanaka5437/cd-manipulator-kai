// Aspi.cpp: CSptiDriver クラスのインプリメンテーション
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "SptiDriver.h"
#include "Setting.h"
#include "PBBuffer.h"

//////////////////////////////////////////////////////////////////////
// 構築/消滅
//////////////////////////////////////////////////////////////////////

static DWORD WINAPI SptiThread(LPVOID Thread)
{
	CSptiDriver *spti = (CSptiDriver*)Thread;
	DWORD BytesReturned;
	DWORD CommandLength;

	while(1){
		WaitForSingleObject(spti->m_hCommandEvent,INFINITE);
		if(InterlockedCompareExchange(&spti->m_ExitFlag, 0, 0) != 0){
			break;
		}
		CommandLength = sizeof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER);
		spti->m_Status = DeviceIoControl(spti->m_hDevice,IOCTL_SCSI_PASS_THROUGH_DIRECT,
			&(spti->m_SptiCmd),CommandLength,&(spti->m_SptiCmd),CommandLength,&BytesReturned,NULL);
		SetEvent(spti->m_hWaitEvent);
	}

	ExitThread(0);
	return 0;
}

CSptiDriver::CSptiDriver()
{
	m_DeviceCount = 0;
	m_CurrentDevice = -1;
	m_hDevice = INVALID_HANDLE_VALUE;
	m_hWaitEvent = CreateEvent(NULL,TRUE,FALSE,NULL);
	m_hCommandEvent = CreateEvent(NULL,FALSE,FALSE,NULL);
	m_ExitFlag = 0;
	m_hThread = NULL;

	if(m_hWaitEvent != NULL && m_hCommandEvent != NULL){
		m_hThread = CreateThread(NULL,0,SptiThread,this,0,&m_ThreadID);
		if(m_hThread != NULL){
			SetThreadPriority(m_hThread,THREAD_PRIORITY_NORMAL);
		}
	}
	Initialize();
}

CSptiDriver::~CSptiDriver()
{
	if(m_hThread != NULL){
		InterlockedExchange(&m_ExitFlag, 1);
		if(m_hCommandEvent != NULL){
			SetEvent(m_hCommandEvent);
		}
		WaitForSingleObject(m_hThread,INFINITE);
		CloseHandle(m_hThread);
		m_hThread = NULL;
	}

	if(m_hDevice != INVALID_HANDLE_VALUE){
		CloseHandle(m_hDevice);
		m_hDevice = INVALID_HANDLE_VALUE;
	}
	if(m_hWaitEvent != NULL){
		CloseHandle(m_hWaitEvent);
		m_hWaitEvent = NULL;
	}
	if(m_hCommandEvent != NULL){
		CloseHandle(m_hCommandEvent);
		m_hCommandEvent = NULL;
	}
}

void CSptiDriver::Initialize()
{
	int i;
	CString cs;

	m_DeviceCount = 0;
	for(i=0;i<26;i++){
		cs.Format("%c:\\",i+'A');
		if(GetDriveType(cs) == DRIVE_CDROM){
			m_Address[m_DeviceCount] = (char)(i+'A');
			m_DeviceCount++;
		}
	}
	SetDevice(0);
}

BOOL CSptiDriver::IsActive()
{
	//   OK
	OSVERSIONINFO osver;

	osver.dwOSVersionInfoSize = sizeof(osver);
	if(GetVersionEx(&osver)){
		if(osver.dwPlatformId == VER_PLATFORM_WIN32_NT){
			return true;
		}
	}
	return false;
}

DWORD CSptiDriver::GetVersion()
{
	//   OK
	return 1;
}

void CSptiDriver::ExecuteCommand(SRB_ExecSCSICmd &cmd)
{
	Execute(cmd,0xffff);
}

void CSptiDriver::Execute(SRB_ExecSCSICmd &cmd, DWORD timeout, DWORD* readError)
{
	DWORD BytesReturned;
	DWORD CommandLength;
	BOOL Status;

	cmd.SRB_Status = 0;
	if(m_hDevice == INVALID_HANDLE_VALUE){
		if(readError) *readError = ERROR_INVALID_HANDLE;
		return;
	}

	//   おまじない的
	memset(&m_SptiCmd,0,sizeof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER));
	m_SptiCmd.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
	m_SptiCmd.sptd.PathId = 0;
	m_SptiCmd.sptd.TargetId = 0;
	m_SptiCmd.sptd.Lun = 0;
	m_SptiCmd.sptd.SenseInfoOffset = offsetof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER, ucSenseBuf);
	m_SptiCmd.sptd.SenseInfoLength = 32;

	//   ここからが設定
	if(cmd.SRB_Flags & SRB_DIR_IN){
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_IN;
	} else if(cmd.SRB_Flags & SRB_DIR_OUT){
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_OUT;
	} else {
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;
	}
	m_SptiCmd.sptd.DataTransferLength = cmd.SRB_BufLen;
	m_SptiCmd.sptd.TimeOutValue = timeout;
	m_SptiCmd.sptd.CdbLength = cmd.SRB_CDBLen;
	memcpy(&(m_SptiCmd.sptd.Cdb),&(cmd.CDBByte),16);

	if(((DWORD)(cmd.SRB_BufPointer) & 0x0f) == 0){
		m_SptiCmd.sptd.DataBuffer = cmd.SRB_BufPointer;
	} else {
		if(m_Buffer.GetBufferSize() < cmd.SRB_BufLen){
			if(m_Buffer.CreateBuffer(cmd.SRB_BufLen) == NULL){
				if(readError) *readError = ERROR_OUTOFMEMORY;
				cmd.SRB_Status = 0;
				return;
			}
		}
		if(m_Buffer.GetBuffer() == NULL){
			if(readError) *readError = ERROR_OUTOFMEMORY;
			cmd.SRB_Status = 0;
			return;
		}
		m_SptiCmd.sptd.DataBuffer = m_Buffer.GetBuffer();
		if(cmd.SRB_Flags & SRB_DIR_OUT){
			memcpy(m_Buffer.GetBuffer(),cmd.SRB_BufPointer,cmd.SRB_BufLen);
		}
	}

	CommandLength = sizeof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER);
	Status = DeviceIoControl(m_hDevice,IOCTL_SCSI_PASS_THROUGH_DIRECT,
		&m_SptiCmd,CommandLength,&m_SptiCmd,CommandLength,&BytesReturned,NULL);
	if(readError) *readError=Status ? ERROR_SUCCESS : GetLastError();

	if(Status && m_SptiCmd.sptd.ScsiStatus == 0){
		cmd.SRB_Status = SS_COMP;
	}

	if(((DWORD)(cmd.SRB_BufPointer) & 0x0f) != 0){
		if(cmd.SRB_Flags & SRB_DIR_IN){
			memcpy(cmd.SRB_BufPointer,m_Buffer.GetBuffer(),cmd.SRB_BufLen);
		}
	}
	memcpy(cmd.SenseArea,m_SptiCmd.ucSenseBuf,32);

	return;
}

bool CSptiDriver::ExactRead(SRB_ExecSCSICmd &cmd, DWORD timeout, DWORD* readError)
{
	Execute(cmd,timeout,readError);
	return cmd.SRB_Status == SS_COMP && m_SptiCmd.sptd.DataTransferLength == cmd.SRB_BufLen;
}

void CSptiDriver::InitialAsync(void)
{
	SetEvent(m_hWaitEvent);
	ResetEvent(m_hCommandEvent);
	memset(&m_SptiCmd,0,sizeof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER));
	m_Status = TRUE;
	m_SptiCmd.sptd.ScsiStatus = 0;
	m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;

	debug = 0;
}

//   wait for the last asynchronous command and report its result
bool CSptiDriver::FinalizeAsync(SRB_ExecSCSICmd &cmd)
{
	bool success;

	WaitForSingleObject(m_hWaitEvent,INFINITE);
	success = m_Status && m_SptiCmd.sptd.ScsiStatus == 0;
	cmd.SRB_Status = success ? SS_COMP : 0;
	memcpy(cmd.SenseArea,m_SptiCmd.ucSenseBuf,32);
	m_Status = TRUE;
	m_SptiCmd.sptd.ScsiStatus = 0;
	return success;
}

bool CSptiDriver::ExecuteCommandAsync(SRB_ExecSCSICmd &cmd)
{
	if(m_hDevice == INVALID_HANDLE_VALUE){
		cmd.SRB_Status = 0;
		return false;
	}
	WaitForSingleObject(m_hWaitEvent,INFINITE);
	if(m_Status && m_SptiCmd.sptd.ScsiStatus == 0){
		cmd.SRB_Status = SS_COMP;
		memcpy(cmd.SenseArea,m_SptiCmd.ucSenseBuf,32);
	} else {
		cmd.SRB_Status = 0;
		memcpy(cmd.SenseArea,m_SptiCmd.ucSenseBuf,32);
		return false;
	}

	debug++;
	//   おまじない的
	memset(&m_SptiCmd,0,sizeof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER));
	m_SptiCmd.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
	m_SptiCmd.sptd.PathId = 0;
	m_SptiCmd.sptd.TargetId = 0;
	m_SptiCmd.sptd.Lun = 0;
	m_SptiCmd.sptd.SenseInfoOffset = offsetof(SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER, ucSenseBuf);
	m_SptiCmd.sptd.SenseInfoLength = 32;

	//   ここからが設定
	if(cmd.SRB_Flags & SRB_DIR_IN){
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_IN;
	} else if(cmd.SRB_Flags & SRB_DIR_OUT){
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_OUT;
	} else {
		m_SptiCmd.sptd.DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;
	}
	m_SptiCmd.sptd.DataTransferLength = cmd.SRB_BufLen;
	m_SptiCmd.sptd.TimeOutValue = 0xffff;
	m_SptiCmd.sptd.CdbLength = cmd.SRB_CDBLen;
	memcpy(&(m_SptiCmd.sptd.Cdb),&(cmd.CDBByte),16);

	m_SptiCmd.sptd.DataBuffer = cmd.SRB_BufPointer;

	ResetEvent(m_hWaitEvent);
	SetEvent(m_hCommandEvent);

	return true;
}

int CSptiDriver::GetDeviceCount(void)
{
	//   OK
	return m_DeviceCount;
}

void CSptiDriver::SetDevice(int DeviceNo)
{
	//   OK
	CString cs;
	if(m_hDevice != INVALID_HANDLE_VALUE){
		CloseHandle(m_hDevice);
		m_hDevice = INVALID_HANDLE_VALUE;
	}
	if(m_DeviceCount <= 0){
		m_CurrentDevice = -1;
		return;
	}
	if(DeviceNo < 0){
		DeviceNo = 0;
	}
	if(DeviceNo >= m_DeviceCount){
		DeviceNo = m_DeviceCount-1;
	}
	m_CurrentDevice = DeviceNo;
	cs.Format("\\\\.\\%c:",m_Address[m_CurrentDevice]);
	m_hDevice = CreateFile(cs,GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
}

void CSptiDriver::GetDeviceString(CString & Vendor, CString & Product, CString & Revision, CString & BusAddress)
{
	//   OK
	SRB_ExecSCSICmd cmd;
	BYTE Buffer[100];

	Vendor = "";
	Product = "";
	Revision = "";


	//   Inquery
	memset(&cmd,0,sizeof(cmd));
	memset(Buffer,0,100);
	cmd.SRB_BufLen = 100;
	cmd.SRB_BufPointer = Buffer;
	cmd.SRB_Flags  = SRB_DIR_IN;
	cmd.SRB_CDBLen = 6;
	cmd.CDBByte[0] = 0x12;		//   Inquery (SPC)
	cmd.CDBByte[4] = 100;
	ExecuteCommand(cmd);

	if(cmd.SRB_Status == SS_COMP){
		char product[17],revision[5],vendor[9];
		CString DriveStr;

		memcpy(product,Buffer+16,16);
		memcpy(revision,Buffer+32,4);
		memcpy(vendor,Buffer+8,8);
		product[16] = '\0';
		revision[4] = '\0';
		vendor[8] = '\0';
		Product = product;
		Revision = revision;
		Vendor = vendor;

		Product.TrimRight();
		Revision.TrimRight();
		Vendor.TrimRight();
	} else {
		Product = "Unknown";
		Revision = "-";
		Vendor = "-";
	}

	if(m_CurrentDevice >= 0 && m_CurrentDevice < m_DeviceCount){
		BusAddress.Format("%c:",m_Address[m_CurrentDevice]);
	} else {
		BusAddress = "-";
	}
}

int CSptiDriver::GetCurrentDevice(void)
{
	//   OK
	return m_CurrentDevice;
}

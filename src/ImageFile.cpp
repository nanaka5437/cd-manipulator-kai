#include "StdAfx.h"
#include "imagefile.h"

struct t_fmt_chunk_wave {
	DWORD	riff_id;
	DWORD	riff_size;
	DWORD	riff_form_type;

	DWORD	fmt_id;
	DWORD	fmt_size;

	WORD formatType;
	WORD channel;
	DWORD samplesPerSec;
	DWORD bytesPersec;
	WORD blockSize;
	WORD bitsPerSample;

	DWORD	data_id;
	DWORD	data_size;
};

CImageFile::CImageFile(void)
{
	m_hFile = INVALID_HANDLE_VALUE;
	m_hSubFile = INVALID_HANDLE_VALUE;
	m_Type = FILE_DATA;
	m_ImgPos = 0;
	m_SubPos = 0;
	m_WriteError = false;
}

CImageFile::~CImageFile(void)
{
	Close();
}

bool CImageFile::OpenSub(LPCSTR FileName)
{
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		CloseHandle(m_hSubFile);
		m_hSubFile = INVALID_HANDLE_VALUE;
	}
	m_hSubFile = CreateFile(FileName,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
	return (m_hSubFile != INVALID_HANDLE_VALUE);
}

bool CImageFile::Open(LPCSTR FileName, int Type)
{
	Close();
	
	m_Type = Type;
	m_WriteError = false;

	m_hFile = CreateFile(FileName,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
	if(m_hFile == INVALID_HANDLE_VALUE){
		return false;
	}
	if(Type == FILE_AUDIO){
		SetFilePointer(m_hFile,44,NULL,FILE_BEGIN);
	}
	return true;
}

void CImageFile::Close(void)
{
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		CloseHandle(m_hSubFile);
		m_hSubFile = INVALID_HANDLE_VALUE;
	}
	if(m_hFile == INVALID_HANDLE_VALUE){
		return;
	}
	
	if(m_Type == FILE_AUDIO){
		DWORD FilePos;
		struct t_fmt_chunk_wave header;

		FilePos = SetFilePointer(m_hFile,0,NULL,FILE_CURRENT);
		FilePos = (FilePos != INVALID_SET_FILE_POINTER && FilePos >= 44) ? (FilePos - 44) : 0;

		header.riff_id = 'FFIR';
		header.riff_size = FilePos + 36;
		header.riff_form_type = 'EVAW';
		header.fmt_id = ' tmf';
		header.fmt_size = 16;
		header.formatType = 1;
		header.channel = 2;
		header.samplesPerSec = 44100;
		header.bitsPerSample = 16;
		header.blockSize = header.bitsPerSample * header.channel / 8;
		header.bytesPersec = header.blockSize * header.samplesPerSec;
		header.data_id = 'atad';
		header.data_size = FilePos;

		SetFilePointer(m_hFile,0,NULL,FILE_BEGIN);
		if(!WriteFile(m_hFile,&header,44,&FilePos,NULL) || FilePos != 44){
			m_WriteError = true;
		}
	}

	if(m_hFile != INVALID_HANDLE_VALUE){
		CloseHandle(m_hFile);
		m_hFile = INVALID_HANDLE_VALUE;
	}
}

bool CImageFile::AcceptSubCode(void)
{
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		return true;
	}
	return false;
}


void CImageFile::Write(BYTE * Buffer)
{
	if(m_hFile == INVALID_HANDLE_VALUE){
		return;
	}
	DWORD wrote;
	wrote = 0;
	if(!WriteFile(m_hFile,Buffer,2352,&wrote,NULL) || wrote != 2352){
		m_WriteError = true;
	}
}

void CImageFile::WriteSub(BYTE * Buffer)
{
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		DWORD wrote;
		wrote = 0;
		if(!WriteFile(m_hSubFile,Buffer,96,&wrote,NULL) || wrote != 96){
			m_WriteError = true;
		}
	}
}

void CImageFile::SaveFilePointer(void)
{
	if(m_hFile != INVALID_HANDLE_VALUE){
		m_ImgPos = SetFilePointer(m_hFile,0,NULL,FILE_CURRENT);
	}
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		m_SubPos = SetFilePointer(m_hSubFile,0,NULL,FILE_CURRENT);
	}
}

void CImageFile::LoadFilePointer(void)
{
	if(m_hFile != INVALID_HANDLE_VALUE){
		SetFilePointer(m_hFile,m_ImgPos,NULL,FILE_BEGIN);
	}
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		SetFilePointer(m_hSubFile,m_SubPos,NULL,FILE_BEGIN);
	}
}

void CImageFile::SeekFromCurrentPosition(int SeekSectors)
{
	if(m_hFile != INVALID_HANDLE_VALUE){
		DWORD ImgPos = SetFilePointer(m_hFile,0,NULL,FILE_CURRENT);
		if(ImgPos != INVALID_SET_FILE_POINTER){
			LONGLONG nextPos = (LONGLONG)ImgPos + (LONGLONG)SeekSectors * 2352;
			if(nextPos < 0) nextPos = 0;
			SetFilePointer(m_hFile,(LONG)nextPos,NULL,FILE_BEGIN);
		}
	}
	if(m_hSubFile != INVALID_HANDLE_VALUE){
		DWORD SubPos = SetFilePointer(m_hSubFile,0,NULL,FILE_CURRENT);
		if(SubPos != INVALID_SET_FILE_POINTER){
			LONGLONG nextPos = (LONGLONG)SubPos + (LONGLONG)SeekSectors * 96;
			if(nextPos < 0) nextPos = 0;
			SetFilePointer(m_hSubFile,(LONG)nextPos,NULL,FILE_BEGIN);
		}
	}
}

BOOL CImageFile::Read(BYTE * Buffer)
{
	DWORD read = 0;
	if(m_hFile != INVALID_HANDLE_VALUE && m_hSubFile != INVALID_HANDLE_VALUE){
		if(!ReadFile(m_hFile,Buffer,2352,&read,NULL) || read != 2352){
			return FALSE;
		}
		if(!ReadFile(m_hSubFile,Buffer+2352,96,&read,NULL) || read != 96){
			return FALSE;
		}
		return TRUE;
	}
	return FALSE;
}

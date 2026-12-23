#include "StdAfx.h"
#include "WaveFile.h"

struct t_chunk{
	DWORD	chunk_id;
	DWORD	chunk_size;
};

struct t_format{
	WORD	formatType;
	WORD	channel;
	DWORD	samplesPerSec;
	DWORD	bytesPerSec;
	WORD	blockSize;
	WORD	bitsPerSample;
	//   WAVE_FORMAT_EXTENSIBLE
	WORD	extraSize;
	WORD	validBits;
	DWORD	channelMask;
	WORD	subFormat;
};

static bool ReadExact(HANDLE hFile, LPVOID Buffer, DWORD Size)
{
	DWORD read = 0;

	return ReadFile(hFile,Buffer,Size,&read,NULL) && read == Size;
}

bool OpenWaveData(HANDLE hFile, DWORD &DataSize)
{
	struct t_chunk ch;
	struct t_format fmt;
	DWORD type,FileSize,Pos,Next;
	bool FormatOk;

	DataSize = 0;
	if(hFile == INVALID_HANDLE_VALUE){
		return false;
	}
	FileSize = GetFileSize(hFile,NULL);
	if(FileSize == INVALID_FILE_SIZE){
		return false;
	}
	if(!ReadExact(hFile,&ch,sizeof(ch)) || ch.chunk_id != 'FFIR'){
		return false;
	}
	if(!ReadExact(hFile,&type,sizeof(type)) || type != 'EVAW'){
		return false;
	}

	FormatOk = false;
	Pos = 12;
	while(1){
		if(!ReadExact(hFile,&ch,sizeof(ch))){
			return false;
		}
		Pos += sizeof(ch);
		if(ch.chunk_id == 'atad'){
			break;
		}
		if(ch.chunk_size > FileSize - Pos){
			return false;
		}
		if(ch.chunk_id == ' tmf'){
			memset(&fmt,0,sizeof(fmt));
			if(ch.chunk_size < 16 || !ReadExact(hFile,&fmt,(ch.chunk_size < sizeof(fmt)) ? ch.chunk_size : sizeof(fmt))){
				return false;
			}
			FormatOk = (fmt.formatType == 1 || (fmt.formatType == 0xfffe && fmt.subFormat == 1)) &&
				fmt.channel == 2 && fmt.samplesPerSec == 44100 && fmt.bitsPerSample == 16;
		}
		Next = Pos + ch.chunk_size + (ch.chunk_size & 1);
		if(SetFilePointer(hFile,Next,NULL,FILE_BEGIN) == INVALID_SET_FILE_POINTER){
			return false;
		}
		Pos = Next;
	}

	//   chunks after the data are not audio. 0 and 0xffffffff are left by streaming encoders
	DataSize = FileSize - Pos;
	if(ch.chunk_size != 0 && ch.chunk_size < DataSize){
		DataSize = ch.chunk_size;
	}
	return FormatOk;
}

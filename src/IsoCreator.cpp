#include "StdAfx.h"
#include "isocreator.h"
#include <algorithm>
#include <map>
#include <vector>

CIsoCreator::CIsoCreator(void)
{
	WORD Coefficient[15]={
		0x3a16, 0x2c25, 0x3c27,
		0x3d32, 0x7d21, 0x7c36,
		0x6775, 0x6565, 0x7966,
		0x0c75, 0x1e7b, 0x3b34,
		0x3630, 0x3c3d, 0x343e};
	int i,j;
	WORD Counter;
	BYTE *p = (BYTE*)Coefficient;
	BYTE *q = m_CPBuffer+12;

	memset(m_CPBuffer,0,2352);
	Counter = 1;

	for (i = 0; i < 2340; i++) {
		for (j = 0; j < 8; j++) {
			if (Counter & 1) {
				q[i] = q[i] | (1 << j);
			}
			if ((Counter & 1) != ((Counter & 2) >> 1)) {
				Counter = Counter | 0x8000;
			}
			Counter = Counter >> 1;
		}
		q[i] = q[i] ^ (p[i%30] ^ 0x55);
	}

	m_FileList = NULL;
	m_DirList = NULL;
	m_hFile = INVALID_HANDLE_VALUE;
	m_ReadingFile = NULL;
	m_FileFramesWrote = 0;
	m_FileBytesRead = 0;
	m_ReadError = false;
#if COPY_PROTECTION
	m_CopyProtectionSize = 0;
	m_WroteProtection = 0;
#endif
	m_VolumeLabel = "";
	m_hFile = INVALID_HANDLE_VALUE;
}

CIsoCreator::~CIsoCreator(void)
{
	if(m_FileList != NULL){
		delete m_FileList;
	}
	if(m_DirList != NULL){
		delete m_DirList;
	}
	if(m_hFile != INVALID_HANDLE_VALUE){
		CloseHandle(m_hFile);
		m_hFile = INVALID_HANDLE_VALUE;
	}
}

void CIsoCreator::SetParams(LPCSTR VolumeLabel, int CopyProtectionSize)
{
	m_VolumeLabel = VolumeLabel;
	if(m_VolumeLabel.GetLength() > 30){
		m_VolumeLabel = CDirStructure::LeftSJIS(m_VolumeLabel,30);
	}
#if COPY_PROTECTION
	m_CopyProtectionSize = CopyProtectionSize;
	m_WroteProtection = 0;
#endif
}

void CIsoCreator::CreateJolietHeader(CDirStructure * Dir)
{
	int i;
	BYTE Buffer[2048];
	DWORD PathTableSectors;

	m_Dir = Dir;
	m_BufferSize = 0;
	m_DirRecordSize[0] = 0;
	m_DirRecordSize[1] = 0;

	//   write 16 blank sector
	memset(Buffer,0,2048);
	for(i=0;i<0x10;i++){
		m_Writer.WriteHeader(Buffer);
	}

	//   calc PATH TABLE SIZE
	m_PTSizeShort = 10;		//   PATH TABLE for Primary
	m_PTSizeLong  = 10;		//   PATH TABLE for UNICODE
	if(m_Dir->GetDirectory() != NULL){
		m_PTSizeShort += m_Dir->GetDirectory()->CalcPathTableSize(0);
		m_PTSizeLong  += m_Dir->GetDirectory()->CalcPathTableSize(1);
	}

	m_PTBytesShort = m_PTSizeShort;
	m_PTBytesLong  = m_PTSizeLong;
	if(m_PTSizeShort % 2048){
		m_PTSizeShort = m_PTSizeShort / 2048 + 1;
	} else {
		m_PTSizeShort = m_PTSizeShort / 2048;
	}
	if(m_PTSizeLong % 2048){
		m_PTSizeLong = m_PTSizeLong / 2048 + 1;
	} else {
		m_PTSizeLong = m_PTSizeLong / 2048;
	}
	PathTableSectors = (m_PTSizeShort + m_PTSizeLong) * 2;

	//   list directories
	{
		CFileList *p,*q;
		int count;

		if(m_DirList != NULL){
			delete m_DirList;
			m_DirList = NULL;
		}
		m_DirList = new CFileList;
		m_DirList->m_Dir = m_Dir;
		m_DirList->m_No = 1;
		m_DirList->m_ParentNo = 1;
		m_Dir->m_No = 1;


		q = m_DirList;
		p = ListDirectories(m_Dir,m_DirList,0);
		count = 1;
		while(p != q){
			q = p;
			p = ListDirectories(m_Dir,p,count);
			count++;
		}
	}

	//   list files
	{
		if(m_FileList != NULL){
			delete m_FileList;
			m_FileList = NULL;
		}
		ListFiles(m_Dir,m_FileList);
	}

	//   Emulate Directory Record
	{
		CFileList *root,*p;

		p = m_DirList;
		m_DirRecordSize[0] = 0;
		while(p != NULL){
			root = SortFiles(p->m_Dir,0);
			p->m_RecordSize[0] = EmulateDirRecord(root,0,p->m_No,p->m_ParentNo);
			delete root;
			m_DirRecordSize[0] += p->m_RecordSize[0];
			p = p->GetNext();
		}
		p = m_DirList;
		m_DirRecordSize[1] = 0;
		while(p != NULL){
			root = SortFiles(p->m_Dir,1);
			p->m_RecordSize[1] = EmulateDirRecord(root,1,p->m_No,p->m_ParentNo);
			delete root;
			m_DirRecordSize[1] += p->m_RecordSize[1];
			p = p->GetNext();
		}
	}

	//   calc file LBA
	{
		CFileList *p;
		DWORD LBA;
		DWORD LBASize;

		LBA = 0x13 + PathTableSectors + m_DirRecordSize[0] + m_DirRecordSize[1];
#if COPY_PROTECTION
		LBA += m_CopyProtectionSize;
#endif
		p = m_FileList;
		while(p != NULL){
			p->m_LBA = LBA;
			p->m_Dir->m_LBA = LBA;
			LBASize = p->m_Dir->m_FileSize / 2048;
			if(p->m_Dir->m_FileSize % 2048){
				LBASize++;
			}
			if(LBASize == 0){
				LBASize = 1;
			}
			LBA += LBASize;
			p = p->GetNext();
		}
		m_ImageSize = LBA;
	}

	//   create Volume Descriptor
	{
		Buffer[2048];
		CreatePVD(Buffer);
		m_Writer.WriteHeader(Buffer);
		CreateSVD(Buffer);
		m_Writer.WriteHeader(Buffer);
		CreateEVD(Buffer);
		m_Writer.WriteHeader(Buffer);
	}

	//   create Path Table
	{
		CreatePathTable(0);
		CreatePathTable(1);
	}

	//   create Directory Record
	{
		CFileList *root,*p;

		p = m_DirList;
		while(p != NULL){
			root = SortFiles(p->m_Dir,0);
			CreateDirRecord(root,0,p->m_No,p->m_ParentNo);
			delete root;
			p = p->GetNext();
		}
		p = m_DirList;
		while(p != NULL){
			root = SortFiles(p->m_Dir,1);
			CreateDirRecord(root,1,p->m_No,p->m_ParentNo);
			delete root;
			p = p->GetNext();
		}
	}

}

void CIsoCreator::CreatePVD(BYTE *pvd)
{
	DWORD Size;
	SYSTEMTIME st;

	GetSystemTime(&st);		//   GMT, as SetDate and SetDate_L record offset 0
	memset(pvd,0,2048);

	pvd[0x000] = 1;
	memcpy(pvd + 1,"CD001",5);
	pvd[0x006] = 1;
	pvd[0x007] = 0;
	memset(pvd+0x008,0x20,0x20);
	sprintf((char*)(pvd+0x28),"%-32s",(LPCSTR)m_VolumeLabel);
	*((DWORD*)(pvd+0x50)) = m_ImageSize;
	*((DWORD*)(pvd+0x54)) = LeToBe(m_ImageSize);
	*((WORD*)(pvd+0x78)) = 1;
	*((WORD*)(pvd+0x7a)) = LeToBeShort(1);
	*((WORD*)(pvd+0x7c)) = 1;
	*((WORD*)(pvd+0x7e)) = LeToBeShort(1);
	*((WORD*)(pvd+0x80)) = 2048;
	*((WORD*)(pvd+0x82)) = LeToBeShort(2048);
	*((DWORD*)(pvd+0x84)) = m_PTBytesShort;
	*((DWORD*)(pvd+0x88)) = LeToBe(m_PTBytesShort);
	*((DWORD*)(pvd+0x8c)) = 0x13;
	*((DWORD*)(pvd+0x94)) = LeToBe(0x13 + m_PTSizeShort);

	pvd[0x09c] = 0x22;
	Size = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2;
	*((DWORD*)(pvd+0x9e)) = Size;
	*((DWORD*)(pvd+0xa2)) = LeToBe(Size);
	*((DWORD*)(pvd+0xa6)) = (DWORD)(m_DirList->m_RecordSize[0] * 2048);
	*((DWORD*)(pvd+0xaa)) = LeToBe((DWORD)(m_DirList->m_RecordSize[0] * 2048));
	SetDate(pvd+0xae,st);
	pvd[0x0b5] = 2;
	*((WORD*)(pvd+0xb8)) = 1;
	*((WORD*)(pvd+0xba)) = LeToBeShort(1);
	pvd[0x0bb] = 1;
	pvd[0x0bc] = 1;
	pvd[0x0bd] = 0;
	memset(pvd+0x0be,0x20,0x26f);
	SetDate_L(pvd + 0x32d,st);
	SetDate_L(pvd + 0x33e,st);
	memset(pvd + 0x34f,0x30,17*2);
	pvd[0x34f + 16] = 0;
	pvd[0x34f + 16 + 17] = 0;
	pvd[0x371] = 1;			//   file structure version
}

void CIsoCreator::CreateSVD(BYTE *pvd)
{
	DWORD Size;
	SYSTEMTIME st;

	GetSystemTime(&st);		//   GMT, as SetDate and SetDate_L record offset 0
	memset(pvd,0,2048);

	pvd[0x000] = 2;
	memcpy(pvd + 1,"CD001",5);
	pvd[0x006] = 1;
	pvd[0x007] = 0;
	FillSpaces_L(pvd+0x008,0x20);
	{
		CStringW ws(m_VolumeLabel);
		for(int i = 0; i < 16; i++){
			pvd[0x28 + i * 2] = 0x00;
			pvd[0x28 + i * 2 + 1] = 0x20;
		}
		int copyChars = ws.GetLength();
		if(copyChars > 16) copyChars = 16;
		if(copyChars > 0){
			ByteSwapCopy(pvd+0x28,(LPCWSTR)ws,copyChars * 2);
		}
	}
	*((DWORD*)(pvd+0x50)) = m_ImageSize;
	*((DWORD*)(pvd+0x54)) = LeToBe(m_ImageSize);
	pvd[0x58] = 0x25;
	pvd[0x59] = 0x2F;
	pvd[0x5a] = 0x45;
	*((WORD*)(pvd+0x78)) = 1;
	*((WORD*)(pvd+0x7a)) = LeToBeShort(1);
	*((WORD*)(pvd+0x7c)) = 1;
	*((WORD*)(pvd+0x7e)) = LeToBeShort(1);
	*((WORD*)(pvd+0x80)) = 2048;
	*((WORD*)(pvd+0x82)) = LeToBeShort(2048);
	*((DWORD*)(pvd+0x84)) = m_PTBytesLong;
	*((DWORD*)(pvd+0x88)) = LeToBe(m_PTBytesLong);
	*((DWORD*)(pvd+0x8c)) = 0x13 + m_PTSizeShort * 2;
	*((DWORD*)(pvd+0x94)) = LeToBe(0x13 + m_PTSizeShort * 2 + m_PTSizeLong);

	pvd[0x09c] = 0x22;
	Size = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2 + m_DirRecordSize[0];
	*((DWORD*)(pvd+0x9e)) = Size;
	*((DWORD*)(pvd+0xa2)) = LeToBe(Size);
	*((DWORD*)(pvd+0xa6)) = (DWORD)(m_DirList->m_RecordSize[1] * 2048);
	*((DWORD*)(pvd+0xaa)) = LeToBe((DWORD)(m_DirList->m_RecordSize[1] * 2048));
	SetDate(pvd+0xae,st);
	pvd[0x0b5] = 2;
	*((WORD*)(pvd+0xb8)) = 1;
	*((WORD*)(pvd+0xba)) = LeToBeShort(1);
	pvd[0x0bb] = 1;
	pvd[0x0bc] = 1;
	pvd[0x0bd] = 0;
	FillSpaces_L(pvd+0x0be,128*4);
	FillSpaces_L(pvd+0x2be,37);
	FillSpaces_L(pvd+0x2e3,37);
	FillSpaces_L(pvd+0x308,37);
	SetDate_L(pvd + 0x32d,st);
	SetDate_L(pvd + 0x33e,st);
	memset(pvd + 0x34f,0x30,17*2);
	pvd[0x34f + 16] = 0;
	pvd[0x34f + 16 + 17] = 0;
	pvd[0x371] = 1;			//   file structure version
}

//   spaces in UCS-2 (big endian). The last byte of an odd sized field is 0
void CIsoCreator::FillSpaces_L(BYTE * Buffer, int Size)
{
	for(int i = 0; i < Size; i++){
		Buffer[i] = (i & 1) ? 0x20 : 0x00;
	}
}

//   order of the recorded names : Type = 0 bytes, Type = 1 UCS-2
int CIsoCreator::CompareNames(CDirStructure *A,CDirStructure *B,int Type)
{
	if(Type == 0){
		return strcmp(A->m_ImageFileNameShort,B->m_ImageFileNameShort);
	}
	return wcscmp(CStringW(A->m_ImageFileName),CStringW(B->m_ImageFileName));
}

void CIsoCreator::CreateEVD(BYTE *pvd)
{
	memset(pvd,0,2048);

	pvd[0x000] = 0xff;
	memcpy(pvd + 1,"CD001",5);
	pvd[0x006] = 1;
}

CFileList *CIsoCreator::ListFiles(CDirStructure * Dir, CFileList *List)
{
	CDirStructure *p;

	p = Dir->GetFile();
	while(p != NULL){
		//   create new node
		if(m_FileList == NULL){
			m_FileList = new CFileList;
			List = m_FileList;
		} else {
			List = List->CreateNext();
		}
		List->m_Dir = p;
		p = p->GetNext();
	}

	p = Dir->GetDirectory();
	while(p != NULL){
		List = ListFiles(p,List);
		p = p->GetNext();
	}

	return List;
}

CFileList *CIsoCreator::ListDirectories(CDirStructure * Dir, CFileList *List, int Level)
{
	CDirStructure *p;
	CFileList *l;
	DWORD No;

	l = List;
	p = Dir->GetDirectory();

	if(Level == 0){
		while(p != NULL){
			No = l->m_No + 1;
			l = l->CreateNext();
			l->m_Dir = p;
			l->m_ParentNo = Dir->m_No;
			l->m_No = No;
			p->m_No = No;
			p->m_ParentNo = Dir->m_No;

			p = p->GetNext();
		}
	} else {
		while(p != NULL){
			l = ListDirectories(p,l,Level-1);
			p = p->GetNext();
		}
	}

	return l;
}

DWORD CIsoCreator::LeToBe(DWORD Le)
{
	BYTE LeIm[4],BeIm[4];

	*((DWORD*)(LeIm)) = Le;
	BeIm[0] = LeIm[3];
	BeIm[1] = LeIm[2];
	BeIm[2] = LeIm[1];
	BeIm[3] = LeIm[0];

	return *((DWORD*)(BeIm));
}

WORD CIsoCreator::LeToBeShort(WORD Le)
{
	BYTE LeIm[2],BeIm[2];

	*((WORD*)(LeIm)) = Le;
	BeIm[0] = LeIm[1];
	BeIm[1] = LeIm[0];

	return *((WORD*)(BeIm));
}

void CIsoCreator::SetDirRecord(BYTE * Buffer, CDirStructure * Dir)
{
}

void CIsoCreator::SetDate(BYTE * Buffer, SYSTEMTIME & Time)
{
	Buffer[0] = (BYTE)(Time.wYear - 1900);
	Buffer[1] = (BYTE)Time.wMonth;
	Buffer[2] = (BYTE)Time.wDay;
	Buffer[3] = (BYTE)Time.wHour;
	Buffer[4] = (BYTE)Time.wMinute;
	Buffer[5] = (BYTE)Time.wSecond;
	Buffer[6] = 0;
}

void CIsoCreator::SetDate_L(BYTE * Buffer, SYSTEMTIME & Time)
{
	sprintf((char*)Buffer,"%04d%02d%02d%02d%02d%02d%02d",
		Time.wYear,Time.wMonth,Time.wDay,
		Time.wHour,Time.wMinute,Time.wSecond,
		Time.wMilliseconds/10);
	Buffer[16] = 0;
}


void CIsoCreator::WriteBuffer(BYTE *Buffer, int Size)
{
	if(Buffer == NULL || Size == 0){
		if(m_BufferSize == 0){
			return;
		}
		memset(m_Buffer + m_BufferSize,0,2048 - m_BufferSize);
		m_Writer.WriteHeader(m_Buffer);
		m_BufferSize = 0;
	} else {
		if(m_BufferSize + Size > 2048){
			memset(m_Buffer+m_BufferSize,0,2048-m_BufferSize);
			m_Writer.WriteHeader(m_Buffer);
			m_BufferSize = 0;
		}
		memcpy(m_Buffer + m_BufferSize,Buffer,Size);
		m_BufferSize += Size;
	}
}


void CIsoCreator::WriteBufferNB(BYTE *Buffer, int Size)
{
	if(Buffer == NULL || Size == 0){
		if(m_BufferSize == 0){
			return;
		}
		memset(m_Buffer + m_BufferSize,0,2048 - m_BufferSize);
		m_Writer.WriteHeader(m_Buffer);
		m_BufferSize = 0;
	} else {
		if(m_BufferSize + Size > 2048){
			memcpy(m_Buffer + m_BufferSize,Buffer,2048 - m_BufferSize);
			Size -= 2048 - m_BufferSize;
			Buffer += 2048 - m_BufferSize;

			m_Writer.WriteHeader(m_Buffer);
			m_BufferSize = 0;
		}
		memcpy(m_Buffer + m_BufferSize,Buffer,Size);
		m_BufferSize += Size;
	}
}

void CIsoCreator::CreatePathTable(int Type)
{
	DWORD LBA;
	int LeBe;
	BYTE length;
	BYTE Buffer[2048];
	CFileList *p;
	struct Entry { CFileList *List; DWORD LBA; WORD Parent; };
	std::vector<Entry> Table;
	std::map<DWORD,std::vector<Entry>> Children;
	size_t n;

	//   order by level, parent and name. The numbers follow that order
	if(Type == 0){
		LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2;
	} else {
		LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2 + m_DirRecordSize[0];
	}
	for(p = m_DirList;p != NULL;p = p->GetNext()){
		Entry e = {p,LBA,1};
		if(p == m_DirList){
			Table.push_back(e);
		} else {
			Children[p->m_ParentNo].push_back(e);
		}
		LBA += p->m_RecordSize[Type];
	}
	for(n = 0;n < Table.size();n++){
		std::vector<Entry> &c = Children[Table[n].List->m_No];

		std::stable_sort(c.begin(),c.end(),[Type](const Entry &x,const Entry &y){
			return CompareNames(x.List->m_Dir,y.List->m_Dir,Type) < 0;
		});
		for(Entry &e : c){
			e.Parent = (WORD)(n + 1);
			Table.push_back(e);
		}
	}

	for(LeBe = 0;LeBe < 2;LeBe++){
		LBA = Table[0].LBA;

		//   create root directory
		memset(Buffer,0,10);
		Buffer[0] = 0x01;
		if(LeBe){
			*((DWORD*)(Buffer + 2)) = LeToBe(LBA);
		} else {
			*((DWORD*)(Buffer + 2)) = LBA;
		}
		if(LeBe){
			*((WORD*)(Buffer + 6)) = LeToBeShort(1);
		} else {
			*((WORD*)(Buffer + 6)) = 1;
		}
		WriteBuffer(Buffer,10);

		//   create directories
		for(n = 1;n < Table.size();n++){
			p = Table[n].List;
			LBA = Table[n].LBA;
			if(Type == 0){
				length = p->m_Dir->m_ImageFileNameShort.GetLength();
			} else {
				CStringW cw;

				cw = p->m_Dir->m_ImageFileName;
				length = cw.GetLength() * 2;
			}
			memset(Buffer,0,9+length);
			Buffer[0] = length;
			if(LeBe){
				*((DWORD*)(Buffer + 2)) = LeToBe(LBA);
			} else {
				*((DWORD*)(Buffer + 2)) = LBA;
			}
			if(LeBe){
				*((WORD*)(Buffer + 6)) = LeToBeShort(Table[n].Parent);
			} else {
				*((WORD*)(Buffer + 6)) = Table[n].Parent;
			}
			if(Type == 0){
				memcpy(Buffer+8,(LPCSTR)(p->m_Dir->m_ImageFileNameShort),p->m_Dir->m_ImageFileNameShort.GetLength());
			} else {
				CStringW cw;

				cw = p->m_Dir->m_ImageFileName;
				ByteSwapCopy(Buffer+8,(LPCWSTR)(cw),cw.GetLength()*2);
			}

			if(length % 2) length++;
			WriteBufferNB(Buffer,8+length);
		}

		//   flush buffer
		WriteBuffer(NULL,0);
	}
}

CFileList * CIsoCreator::SortFiles(CDirStructure *Dir,int Type)
{
	CFileList *root,*p,*tmp;
	CDirStructure *q;
	DWORD LBA;

	root = NULL;

	q = Dir->GetDirectory();
	while(q != NULL){
		tmp = new CFileList;
		tmp->m_Dir = q;

		p = m_DirList;
		if(Type == 0){
			LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2;
		} else {
			LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2 + m_DirRecordSize[0];
		}
		while(p != NULL){
			if(q == p->m_Dir){
				tmp->m_LBA = LBA;
				tmp->m_No = p->m_No;
				tmp->m_ParentNo = p->m_ParentNo;
				tmp->m_RecordSize[0] = p->m_RecordSize[0];
				tmp->m_RecordSize[1] = p->m_RecordSize[1];
				break;
			}
			LBA += p->m_RecordSize[Type];
			p = p->GetNext();
		}

		root = AddNode(root,tmp,Type);
		q = q->GetNext();
	}

	q = Dir->GetFile();
	while(q != NULL){
		tmp = new CFileList;
		tmp->m_Dir = q;

		p = m_FileList;
/*		while(p != NULL){
			if(p->m_Dir->m_RealFileName == q->m_RealFileName){
				tmp->m_LBA = p->m_LBA;
				tmp->m_No = p->m_No;
				tmp->m_ParentNo = p->m_ParentNo;
				break;
			}
			p = p->GetNext();
		}*/
		tmp->m_LBA = q->m_LBA;
		tmp->m_No = q->m_No;
		tmp->m_ParentNo = q->m_ParentNo;

		root = AddNode(root,tmp,Type);
		q = q->GetNext();
	}

	return root;
}

CFileList * CIsoCreator::AddNode(CFileList * RootNode,CFileList * NewNode,int Type)
{
	CFileList *p,*q;

	p = NewNode;
	if(RootNode == NULL){
		return p;
	} else if(CompareNames(p->m_Dir,RootNode->m_Dir,Type) < 0){
		p->SetNext(RootNode);
		return p;
	} else {
		q = RootNode;
		while(q != NULL){
			if(q->GetNext() == NULL){
				q->SetNext(p);
				break;
			} else if(CompareNames(p->m_Dir,q->GetNext()->m_Dir,Type) < 0){
				p->SetNext(q->GetNext());
				q->SetNext(p);
				break;
			}
			q = q->GetNext();
		}
		return RootNode;
	}
}

DWORD CIsoCreator::EmulateDirRecord(CFileList * List,int Type,DWORD Current,DWORD Parent)
{
	DWORD length;
	DWORD Size,r;

	Size = 34*2;

	while(List != NULL){
		if(Type == 0){
			length = List->m_Dir->m_ImageFileNameShort.GetLength();
			if(!List->m_Dir->m_IsDirectory){
				length += 2;
			}
		} else {
			CStringW cw;
			cw = List->m_Dir->m_ImageFileName;
			length = cw.GetLength() * 2;
			if(!List->m_Dir->m_IsDirectory){
				length += 4;
			}
		}
		r = length + 33;
		if(r % 2) r++;

		if(((Size % 2048) + r) > 2048){
			Size += 2048 - (Size % 2048);
		}
		Size += r;

		List = List->GetNext();
	}

	//   flush buffer
	if((Size % 2048) == 0){
		return Size / 2048;
	} else {
		return (Size / 2048) + 1;
	}
}

void CIsoCreator::CreateDirRecord(CFileList * List,int Type,DWORD Current,DWORD Parent)
{
	DWORD LBA,CurrentLBA,ParentLBA,CurrentSize,ParentSize,length;
	CFileList *p;
	BYTE Buffer[2048];
	SYSTEMTIME st;
	struct tm *tmp;
	CTime tme = CTime::GetCurrentTime();

	struct tm utc;
	tmp = tme.GetGmtTm(&utc);
	st.wYear = tmp->tm_year + 1900;
	st.wMonth = tmp->tm_mon + 1;
	st.wDay = tmp->tm_mday;
	st.wDayOfWeek = tmp->tm_wday;
	st.wHour = tmp->tm_hour;
	st.wMinute = tmp->tm_min;
	st.wSecond = tmp->tm_sec;
	st.wMilliseconds = 0;

	if(Type == 0){
		LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2;
	} else {
		LBA = 0x13 + (m_PTSizeShort + m_PTSizeLong) * 2 + m_DirRecordSize[0];
	}

	CurrentLBA = 0;
	ParentLBA = 0;
	CurrentSize = 0;
	ParentSize = 0;

	p = m_DirList;
	while(p != NULL){
		if(p->m_No == Current){
			CurrentLBA = LBA;
			CurrentSize = p->m_RecordSize[Type] * 2048;
		}
		if(p->m_No == Parent){
			ParentLBA = LBA;
			ParentSize = p->m_RecordSize[Type] * 2048;
		}
		if(CurrentSize > 0 && ParentSize > 0) break;
		LBA += p->m_RecordSize[Type];
		p = p->GetNext();
	}

	//   create current dir record
	memset(Buffer,0,36);
	Buffer[ 0] = 34;
	*((DWORD*)(Buffer +  2)) = CurrentLBA;
	*((DWORD*)(Buffer +  6)) = LeToBe(CurrentLBA);
	*((DWORD*)(Buffer + 10)) = CurrentSize;
	*((DWORD*)(Buffer + 14)) = LeToBe(CurrentSize);
	SetDate(Buffer+18,st);
	Buffer[25] = 0x02;
	*((WORD*)(Buffer + 28)) = 1;
	*((WORD*)(Buffer + 30)) = LeToBeShort(1);
	Buffer[32] = 1;
	WriteBuffer(Buffer,34);

	//   create parent dir record
	Buffer[ 0] = 34;
	*((DWORD*)(Buffer +  2)) = ParentLBA;
	*((DWORD*)(Buffer +  6)) = LeToBe(ParentLBA);
	*((DWORD*)(Buffer + 10)) = ParentSize;
	*((DWORD*)(Buffer + 14)) = LeToBe(ParentSize);
	Buffer[33] = 1;
	WriteBuffer(Buffer,34);

	while(List != NULL){
		if(Type == 0){
			length = List->m_Dir->m_ImageFileNameShort.GetLength();
			if(!List->m_Dir->m_IsDirectory){
				length += 2;
			}
		} else {
			CStringW cw;
			cw = List->m_Dir->m_ImageFileName;
			length = cw.GetLength() * 2;
			if(!List->m_Dir->m_IsDirectory){
				length += 4;
			}
		}
		memset(Buffer,0,34+length);
		Buffer[ 0] = (BYTE)(length + 33);
		if(Buffer[0] % 2) Buffer[0]++;
		*((DWORD*)(Buffer +  2)) = List->m_LBA;
		*((DWORD*)(Buffer +  6)) = LeToBe(List->m_LBA);
		if(List->m_Dir->m_IsDirectory){
			*((DWORD*)(Buffer + 10)) = List->m_RecordSize[Type] * 2048;
			*((DWORD*)(Buffer + 14)) = LeToBe(List->m_RecordSize[Type] * 2048);
			SetDate(Buffer+18,st);
			Buffer[25] = 0x02;
		} else {
			*((DWORD*)(Buffer + 10)) = List->m_Dir->m_FileSize;
			*((DWORD*)(Buffer + 14)) = LeToBe(List->m_Dir->m_FileSize);
			SetDate(Buffer+18,(List->m_Dir->m_TimeStamp));
			Buffer[25] = 0x00;
		}
		*((WORD*)(Buffer + 28)) = 1;
		*((WORD*)(Buffer + 30)) = LeToBeShort(1);
		Buffer[32] = (BYTE)length;
		if(Type == 0){
			CString cs;
			cs = List->m_Dir->m_ImageFileNameShort + ";1";
			memcpy(Buffer+33,(LPCSTR)cs,length);
		} else {
			CStringW cw;
			cw = List->m_Dir->m_ImageFileName + ";1";
			ByteSwapCopy(Buffer+33,(LPCWSTR)cw,length);
		}
		WriteBuffer(Buffer,Buffer[0]);

		List = List->GetNext();
	}

	//   flush buffer
	WriteBuffer(NULL,0);
}

void CIsoCreator::InitializeReading(void)
{
	m_ReadingFile = m_FileList;
	m_ReadError = false;
	m_ReadErrorFile.Empty();
	if(m_hFile != INVALID_HANDLE_VALUE){
		CloseHandle(m_hFile);
		m_hFile = INVALID_HANDLE_VALUE;
	}
}

void CIsoCreator::SetReadError(void)
{
	m_ReadError = true;
	if(m_ReadingFile != NULL){
		m_ReadErrorFile = m_ReadingFile->m_Dir->m_RealFileName;
	}
}

//   false : no more files, or a source file is unusable (see HasReadError)
bool CIsoCreator::OpenReadFile(void)
{
	DWORD high = 0;
	DWORD size;

	if(m_ReadError){
		return false;
	}
	CloseReadFile();
	if(m_ReadingFile == NULL){
		return false;
	}
	m_hFile = CreateFile(m_ReadingFile->m_Dir->m_RealFileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
	if(m_hFile == INVALID_HANDLE_VALUE){
		SetReadError();
		return false;
	}
	//   the directory records and LBAs already depend on the recorded size
	size = GetFileSize(m_hFile,&high);
	if(high != 0 || size != m_ReadingFile->m_Dir->m_FileSize){
		SetReadError();
		return false;
	}
	m_FileFramesWrote = 0;
	m_FileBytesRead = 0;

	return true;
}

void CIsoCreator::CloseReadFile(void)
{
	if(m_hFile == INVALID_HANDLE_VALUE){
		return;
	}
	CloseHandle(m_hFile);
	m_hFile = INVALID_HANDLE_VALUE;
	if(m_ReadingFile != NULL){
		m_ReadingFile = m_ReadingFile->GetNext();
	}
}

bool CIsoCreator::GetHeaderFrame(BYTE * Buffer)
{
	if(m_Writer.GetHeaderFrame(Buffer)){
		return true;
	}
	return false;
}

#if COPY_PROTECTION
bool CIsoCreator::GetProtectionArea(BYTE * Buffer)
{
	if(m_WroteProtection < m_CopyProtectionSize){
		m_Writer.GenerateData(Buffer,m_CPBuffer+16);
		if((m_WroteProtection % 3) != 2){
			if(m_WroteProtection >= 150 && (m_CopyProtectionSize - m_WroteProtection) >= 150){
				memcpy(Buffer,m_CPBuffer,2352);
			}
		}
		m_WroteProtection++;
		return true;
	}
	return false;
}
#endif

void CIsoCreator::CreateZeroSector(BYTE * Buffer)
{
	memset(m_Buffer,0,2048);
	m_Writer.GenerateData(Buffer,m_Buffer);
}

bool CIsoCreator::GetFrame(BYTE * Buffer)
{
	DWORD read = 0;
	DWORD want;

	if(m_ReadError || m_hFile == INVALID_HANDLE_VALUE || m_ReadingFile == NULL){
		return false;
	}
	//   an empty file still occupies one sector
	if(m_FileFramesWrote > 0 && m_FileBytesRead >= m_ReadingFile->m_Dir->m_FileSize){
		if(!OpenReadFile()){
			return false;
		}
	}
	want = m_ReadingFile->m_Dir->m_FileSize - m_FileBytesRead;
	if(want > 2048){
		want = 2048;
	}
	if(want > 0 && (!ReadFile(m_hFile,m_Buffer,want,&read,NULL) || read != want)){
		SetReadError();
		return false;
	}
	if(want < 2048){
		memset(m_Buffer+want,0,2048-want);
	}
	m_FileBytesRead += want;
	m_FileFramesWrote++;

	m_Writer.GenerateData(Buffer,m_Buffer);
	return true;
}

void CIsoCreator::ByteSwapCopy(void * Buffer, const void * Source, DWORD CopyCount)
{
	const BYTE *src = (BYTE*)Source;
	BYTE *dest = (BYTE*)Buffer;

	while(CopyCount >= 2){
		dest[0] = src[1];
		dest[1] = src[0];
		CopyCount -= 2;
		dest += 2;
		src += 2;
	}
}

DWORD CIsoCreator::GetCurrentLBA(void)
{
	return m_Writer.GetLBA() - 150;
}

DWORD CIsoCreator::GetImageSize(void)
{
	return m_ImageSize;
}

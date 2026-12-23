#include "StdAfx.h"
#include "OverwriteConfirm.h"
#include "Setting.h"

bool ConfirmOverwriteFiles(CWnd *Parent, const std::vector<CString> &Files)
{
	const int MaxLines = 10;
	CString Existing;
	int Count = 0;

	for(const CString &File : Files){
		if(GetFileAttributes(File) == INVALID_FILE_ATTRIBUTES){
			continue;
		}
		if(++Count <= MaxLines){
			Existing += "\n" + File;
		}
	}
	if(Count == 0){
		return true;
	}
	if(Count > MaxLines){
		CString More;

		More.Format("\n... (+%d)",Count - MaxLines);
		Existing += More;
	}
	return Parent->MessageBox(theSetting.m_Lang.Kai(KaiText::OverwriteImage) + "\n" + Existing,
		WARNING_MSG,MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

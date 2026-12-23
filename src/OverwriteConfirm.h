#pragma once
#include <vector>

//   Ask before overwriting those of Files that already exist.
//   true : nothing exists, or the user agreed
bool ConfirmOverwriteFiles(CWnd *Parent, const std::vector<CString> &Files);

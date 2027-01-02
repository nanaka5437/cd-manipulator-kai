#pragma once

#include "CDMRevision.h"

#ifndef REV_FILE_NUM
#define REV_FILE_NUM 0
#endif

#define CDM_PRODUCT_NAME "CD Manipulator Kai"
#define CDM_BASE_VERSION "2.70-kai.13"

#ifdef CDM_GENERATED_APP_VERSION
#define APP_VERSION CDM_GENERATED_APP_VERSION
#else
#define APP_VERSION CDM_BASE_VERSION
#endif

#define CDM_FILE_VERSION 2,70,13,REV_FILE_NUM

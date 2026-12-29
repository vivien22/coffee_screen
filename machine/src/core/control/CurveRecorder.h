// CurveRecorder: what records the curve of a coffee, chosen with the journal that keeps it (storage/Journal.h). The same functions on both boards.
#pragma once
#ifdef JOURNAL_IN_FILES
#include "CurveRecorderXiao.h"
#else
#include "FlowRecorder.h"
typedef FlowRecorder CurveRecorder;
#endif

#ifndef WFM_UNRAR_H
#define WFM_UNRAR_H

#include "WfmEngine.h"
#include "../../../Common/MyCom.h"
#include "../../../Common/MyString.h"
#include "../../Archive/IArchive.h"

// Returns a decoder-only adapter. UnRAR never receives an output path.
IInArchive *WfmCreateUnrarArchive(const UString &source,
    const WfmEngineCallbacks *callbacks);

#endif
